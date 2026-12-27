#include "fswth/libraries/graphic/graphicxb/XBDrawState.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <iterator>

#include "fswth/libraries/graphic/graphicxb/XBFlatDraws.h"
#include "fswth/libraries/graphic/graphicxb/XBIndexBuffer.h"
#include "fswth/libraries/graphic/graphicxb/XBKnownDraws.h"
#include "fswth/libraries/graphic/graphicxb/XBRenderCooky.h"
#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/graphic/graphicxb/XBSurface.h"
#include "fswth/libraries/graphic/graphicxb/XBVertexBuffer.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/runtime/picture.h"

namespace fswth {

using namespace fsw;

static gpu::Compare ToCompare(uint32_t v) {
    return static_cast<gpu::Compare>(v & 7);  // the same order from "never" to "always"
}

static gpu::Factor ToFactor(uint32_t v) {
    using enum gpu::Factor;
    switch (v) {
    case 0: return Zero;
    case 1: return One;
    case 0x300: return SrcColour;
    case 0x301: return InvSrcColour;
    case 0x302: return SrcAlpha;
    case 0x303: return InvSrcAlpha;
    case 0x304: return DstAlpha;
    case 0x305: return InvDstAlpha;
    case 0x306: return DstColour;
    case 0x307: return InvDstColour;
    case 0x308: return SrcAlphaSaturate;
    case 0x8001: return Constant;
    case 0x8002: return InvConstant;
    case 0x8003: return ConstantAlpha;
    case 0x8004: return InvConstantAlpha;
    }
    return One;
}

static gpu::BlendOp ToBlendOp(uint32_t v) {
    using enum gpu::BlendOp;
    switch (v) {
    case 0x8007: return Min;
    case 0x8008: return Max;
    case 0x800a: return Subtract;
    case 0x800b: return ReverseSubtract;
    }
    return Add;
}

static gpu::StencilOp ToStencilOp(uint32_t v) {
    using enum gpu::StencilOp;
    switch (v) {
    case 0: return Zero;
    case 0x1e01: return Replace;
    case 0x1e02: return IncrementClamp;
    case 0x1e03: return DecrementClamp;
    case 0x150a: return Invert;
    case 0x8507: return IncrementWrap;
    case 0x8508: return DecrementWrap;
    }
    return Keep;
}

static int ToAlphaTest(uint32_t v) {
    switch (v) {
    case 0x204: return 1;
    case 0x206: return 2;
    case 0x201: return 3;
    case 0x202: return 4;
    case 0x205: return 5;
    case 0x203: return 6;
    }
    return 0;
}

static gpu::Topology ToTopology(ZeroPrimitiveType type) {
    switch (type) {
    case ZERO_PRIMITIVE_POINTLIST: return gpu::Topology::Points;
    case ZERO_PRIMITIVE_LINELIST: return gpu::Topology::Lines;
    case ZERO_PRIMITIVE_LINESTRIP: return gpu::Topology::LineStrip;
    case ZERO_PRIMITIVE_TRIANGLESTRIP: return gpu::Topology::Strip;
    case ZERO_PRIMITIVE_TRIANGLEFAN: return gpu::Topology::Fan;
    case ZERO_PRIMITIVE_QUADLIST: return gpu::Topology::Quads;
    default: return gpu::Topology::Triangles;
    }
}

static void Unpack(uint32_t argb, float (&out)[4]) {
    for (int i = 0; i < 4; i++)
        out[i] = static_cast<float>(argb >> (i == 3 ? 24 : 16 - 8 * i) & 0xff) / 255.0f;
}

XBDrawState::XBDrawState() {
    Reset();
}

void XBDrawState::Reset() {
    _Frame = {};
    _Lighting = {};
    _Surface = {};
    _nObjects = 3;
    for (ZeroVector4 &row : _Objects)
        row.Set(0.0f, 0.0f, 0.0f, 0.0f);
    _Objects[0].x = _Objects[1].y = _Objects[2].z = 1.0f;
    std::fill(std::begin(_Surface.texel), std::end(_Surface.texel), 1.0f);
    std::fill(std::begin(_Surface.uvScale), std::end(_Surface.uvScale), 1.0f);
    _Surface.position[0] = _Surface.direction[0] = _Surface.direction[2] = 1.0f;
    _Dirty = 15;
    for (auto &sent : _Sent)
        sent.clear();
    std::fill(std::begin(_RStates), std::end(_RStates), 0u);
    _Draw = {};
    for (int i = 0; i < 4; i++) {
        _Samplers[i] = {};
        _pTextures[i] = nullptr;
    }
    _pColor = _pDepth = nullptr;
    _bTargetDirty = true;
    _nCube = 0;
    _nPrimitives = 0;
    _Codec = 0;
    _PositionRange = 1.0f;
    _CodecFormat = 0;
    _bCodecDirty = true;
    _Width = 640.0f;
    _Height = 480.0f;
    _Wide = _Tall = 1.0f;
    _bWhole = false;
    _bAlphaKill = _bAlphaZero = false;
    _Owner = _Name = 0;
    _bMainView = false;
    SetPlaces(nullptr);
    SetHeld(gpu::Held::None);
    _bStepped = false;
    _pCovered = nullptr;
    _nCovered = 0;
}

void XBDrawState::NewFrame() {
    _pCovered = nullptr;
    _Dirty = 15;
    for (auto &sent : _Sent)
        sent.clear();
    _bTargetDirty = true;
    _nPrimitives = 0;
    _Names.clear();
    XBKnownDraws::Get().NewPicture();
}

void XBDrawState::BeginList(const Targets &Targets) {
    _Targets = Targets;
    _Dirty = 15;
    for (auto &sent : _Sent)
        sent.clear();
    _bTargetDirty = _bTouched = true;
    _nFrameVersion++;
}

XBDrawState::Target XBDrawState::GetTarget(const XBSurface &Surface) const {
    for (const Target &target : _Targets)
        if (target.pSurface == &Surface)
            return target;
    return {&Surface, 0, Surface.GetPixelWidth(), Surface.GetPixelHeight()};
}

uint32_t XBDrawState::TextureOf(XBSurface &Surface) const {
    const uint32_t known = Surface.IsTarget() ? GetTarget(Surface).nTexture : 0;
    return known ? known : Surface.GetTexture();
}

void XBDrawState::SetOwner(const void *pOwner) {
    _Owner = reinterpret_cast<uintptr_t>(pOwner);
    if (!_Names.empty())
        if (const auto it = _Names.find(pOwner); it != _Names.end())
            _Owner = it->second;
}

void XBDrawState::NameObject(const void *pObject) {
    if (_Name && gpu::Get().Following())
        _Names[pObject] = _Name++;
}

void XBDrawState::SetObjects(const ZeroVector4 *pRows, int nRows) {
    _nObjects = std::min(nRows, 144);
    std::copy_n(pRows, _nObjects, _Objects);
    Touch(OBJECTS);
}

void XBDrawState::SetParam(int n, const float *pValue) {
    std::memcpy(_Surface.param[n], pValue, sizeof _Surface.param[n]);
    Touch(SURFACE);
}

void XBDrawState::SetScroll(int n, const float *pValue) {
    std::memcpy(_Surface.scroll[n], pValue, sizeof _Surface.scroll[n]);
    Touch(SURFACE);
}

void XBDrawState::SetCustom(int n, const float *pValue, int nCount) {
    std::memcpy(_Surface.custom[n], pValue, sizeof(float[4]) * static_cast<size_t>(nCount));
    Touch(SURFACE);
}

// At the distance d a colour keeps 2 to the power of x, and y, of itself. Both are air[0].xy + d * (air[0].zw + d * air[1].xy),
// so all kinds of fog are the same steps for the chip
void FrameConstants::SetFog(float Kind) {
    fogRange[3] = Kind;
    const float power = fogRange[2] * -1.442695f, share = Kind == 3.0f ? 1.0f / (fogRange[1] - fogRange[0]) : 0.0f;
    air[0][0] = Kind == 3.0f ? -100.0f : 0.0f;
    air[0][1] = fogRange[1] * share;
    air[0][2] = Kind == 1.0f ? power : 0.0f;
    air[0][3] = -share;
    air[1][0] = Kind == 2.0f ? power * fogRange[2] : 0.0f;
    air[1][1] = air[1][2] = air[1][3] = 0.0f;
}

void XBDrawState::SetRenderState(ZeroRenderStateType State, uint32_t Value) {
    _RStates[State] = Value;
    gpu::State &s = _Draw.state;
    switch (State) {
    case ZERO_RENDERSTATE_CULLMODE:
        s.cull = Value == 0x900 ? gpu::Cull::Clockwise : Value == 0x901 ? gpu::Cull::CounterClockwise :
                 Value == CULL_COUNT ? gpu::Cull::Count : gpu::Cull::None;
        break;
    case ZERO_RENDERSTATE_ZENABLE: s.depthTest = Value != 0; break;
    case ZERO_RENDERSTATE_ZWRITEENABLE: s.depthWrite = Value != 0; break;
    case ZERO_RENDERSTATE_ZFUNC: s.depthFunc = ToCompare(Value); break;
    case ZERO_RENDERSTATE_ZBIAS: {
        // (The whole number is negated: -0 for none would be another draw to those that are kept)
        const auto offset = static_cast<float>(-static_cast<int>(Value));
        _Draw.depthBias = offset;
        _Draw.slopeBias = offset * 0.25f;
        break;
    }
    case ZERO_RENDERSTATE_SOLIDOFFSETENABLE:
    case ZERO_RENDERSTATE_POLYGONOFFSETZOFFSET:
    case ZERO_RENDERSTATE_POLYGONOFFSETZSLOPESCALE: {
        const bool on = _RStates[ZERO_RENDERSTATE_SOLIDOFFSETENABLE] != 0;
        _Draw.depthBias = on ? std::bit_cast<float>(_RStates[ZERO_RENDERSTATE_POLYGONOFFSETZOFFSET]) + 0.0f : 0.0f;
        _Draw.slopeBias = on ? std::bit_cast<float>(_RStates[ZERO_RENDERSTATE_POLYGONOFFSETZSLOPESCALE]) + 0.0f : 0.0f;
        break;
    }
    case ZERO_RENDERSTATE_ALPHABLENDENABLE: s.blend = Value != 0; break;
    case ZERO_RENDERSTATE_SRCBLEND: s.source = ToFactor(Value); break;
    case ZERO_RENDERSTATE_DESTBLEND: s.destination = ToFactor(Value); break;
    case ZERO_RENDERSTATE_BLENDOP: s.blendOp = ToBlendOp(Value); break;
    case ZERO_RENDERSTATE_BLENDCOLOR:
        _Draw.blendColour = (Value & 0xff00ff00) | (Value >> 16 & 0xff) | (Value & 0xff) << 16;
        break;
    case ZERO_RENDERSTATE_ALPHAREF: _Draw.alphaReference = static_cast<uint8_t>(Value); break;
    case ZERO_RENDERSTATE_COLORWRITEENABLE:
        s.writeMask = static_cast<uint8_t>((Value >> 16 & 1) | (Value >> 8 & 1) << 1 | (Value & 1) << 2 |
                                           (Value >> 24 & 1) << 3);
        break;
    case ZERO_RENDERSTATE_STENCILENABLE: s.stencil = Value != 0; break;
    case ZERO_RENDERSTATE_STENCILFAIL: s.stencilFail = ToStencilOp(Value); break;
    case ZERO_RENDERSTATE_STENCILZFAIL: s.stencilDepthFail = ToStencilOp(Value); break;
    case ZERO_RENDERSTATE_STENCILPASS: s.stencilPass = ToStencilOp(Value); break;
    case ZERO_RENDERSTATE_STENCILFUNC: s.stencilFunc = ToCompare(Value); break;
    case ZERO_RENDERSTATE_STENCILREF: _Draw.stencilReference = static_cast<uint8_t>(Value); break;
    case ZERO_RENDERSTATE_STENCILMASK: s.stencilKeep = static_cast<uint8_t>(~Value); break;  // STENCILWRITEMASK too
    case ZERO_RENDERSTATE_FOGTABLEMODE: _nFrameVersion++, _bTouched = true; [[fallthrough]];
    case ZERO_RENDERSTATE_FOGENABLE: {
        const float mode = _RStates[ZERO_RENDERSTATE_FOGENABLE] ? static_cast<float>(_RStates[ZERO_RENDERSTATE_FOGTABLEMODE]) : 0.0f;
        if (_Frame.fogRange[3] != mode) {
            _Frame.SetFog(mode);
            Touch(FRAME);
        }
        break;
    }
    case ZERO_RENDERSTATE_FOGCOLOR: Unpack(Value, Frame().fogColour); break;
    case ZERO_RENDERSTATE_FOGSTART:
    case ZERO_RENDERSTATE_FOGEND:
    case ZERO_RENDERSTATE_FOGDENSITY:
        Frame().fogRange[State - ZERO_RENDERSTATE_FOGSTART] = std::bit_cast<float>(Value);
        _Frame.SetFog(_Frame.fogRange[3]);
        break;
    default: break;
    }
}

void XBDrawState::SetTextureState(int nStage, ZeroTextureStageType State, uint32_t Value) {
    static constexpr gpu::Address ADDRESS[8] = {gpu::Address::Wrap, gpu::Address::Wrap, gpu::Address::Mirror,
            gpu::Address::Clamp, gpu::Address::Border, gpu::Address::Clamp, gpu::Address::Wrap, gpu::Address::Wrap};
    gpu::Sampler &s = _Samplers[nStage];
    switch (State) {
    case ZERO_TEXTURESTAGE_ALPHAKILL:
        if (nStage == 0)
            _bAlphaKill = Value != 0;
        return;
    case ZERO_TEXTURESTAGE_ADDRESSU: s.u = ADDRESS[Value & 7]; break;
    case ZERO_TEXTURESTAGE_ADDRESSV: s.v = ADDRESS[Value & 7]; break;
    case ZERO_TEXTURESTAGE_ADDRESSW: s.w = ADDRESS[Value & 7]; break;
    case ZERO_TEXTURESTAGE_BORDERCOLOR: s.whiteBorder = Value != 0; break;
    case ZERO_TEXTURESTAGE_MAGFILTER: s.magnify = static_cast<gpu::Filter>(std::min(Value, 3u)); break;
    case ZERO_TEXTURESTAGE_MINFILTER: s.minify = static_cast<gpu::Filter>(std::min(Value, 3u)); break;
    case ZERO_TEXTURESTAGE_MIPFILTER: s.mip = static_cast<gpu::Filter>(std::min(Value, 3u)); break;
    case ZERO_TEXTURESTAGE_MIPMAPLODBIAS:
        s.lodBias = static_cast<int8_t>(std::clamp(std::bit_cast<float>(Value) * 16.0f, -127.0f, 127.0f));
        break;
    case ZERO_TEXTURESTAGE_MAXMIPLEVEL: s.firstLevel = static_cast<uint8_t>(Value); break;
    case ZERO_TEXTURESTAGE_MAXANISOTROPY: s.anisotropy = static_cast<uint8_t>(Value); break;
    default: return;
    }
    _Draw.sampler[static_cast<size_t>(nStage)] = s.Key();
}

void XBDrawState::EndLights(int nFrom) {
    for (int i = nFrom; i < static_cast<int>(std::size(_Lighting.light)); i++) {
        const auto &light = _Lighting.light[i];
        if (std::any_of(light.position, light.position + 4, [](float v) { return v != 0.0f; }) ||
                std::any_of(light.colour, light.colour + 4, [](float v) { return v != 0.0f; }))
            std::memset(&Lighting().light[i], 0, sizeof light);
    }
}

void XBDrawState::SetTexture(int nStage, XBSurface *pSurface) {
    _pTextures[nStage] = pSurface;
    // Some formats are addressed by texels
    const bool texels = pSurface && XBSurface::IsLinearFormat(pSurface->GetPixelFormatIndex());
    const float u = texels ? 1.0f / static_cast<float>(pSurface->GetWidth()) : 1.0f;
    const float v = texels ? 1.0f / static_cast<float>(pSurface->GetHeight()) : 1.0f;
    float *texel = &_Surface.texel[nStage * 2];
    if (texel[0] != u || texel[1] != v) {
        texel[0] = u;
        texel[1] = v;
        Touch(SURFACE);
    }
}

void XBDrawState::SetTarget(XBSurface *pColor, XBSurface *pDepth) {
    _pColor = pColor;
    _pDepth = pDepth;
    _bTargetDirty = true;
}

void XBDrawState::SetPixelScale(float Width, float Height, float Wide, float Tall) {
    _Width = Width;
    _Height = Height;
    _Wide = Wide;
    _Tall = Tall;
    FrameConstants &f = Frame();
    f.pixel[0] = 2.0f / (Width * (_bWhole ? 1.0f : Wide));
    f.pixel[1] = -2.0f / (Height * (_bWhole ? 1.0f : Tall));
    f.pixel[2] = _bWhole ? -1.0f : -1.0f / Wide;
    f.pixel[3] = _bWhole ? 1.0f : 1.0f / Tall;
    f.screenTexture[0] = 0.5f;
    f.screenTexture[1] = -0.5f;
    f.screenTexture[2] = f.screenTexture[3] = 0.5f;
}

// A picture on the screen that covers its whole width also covers what a wider display has beside it; on a narrower one
// the same goes for its height
void XBDrawState::UpdateScreen(bool Whole) {
    if (_bWhole == Whole)
        return;
    _bWhole = Whole;
    SetPixelScale(_Width, _Height, _Wide, _Tall);
}

void XBDrawState::SetCodec(uint32_t Codec, float PositionRange) {
    if (_Codec == Codec && _PositionRange == PositionRange)
        return;
    _Codec = Codec;
    _PositionRange = PositionRange;
    _bCodecDirty = true;
}

// Packed attributes come as -1..1 (shorts) or 0..1 (bytes). In the original
// - the shorts of the texture coordinates are whole numbers with the scale and offset of the set's code: as they are
//   (texels), in 1/2048, or as 0..1;
// - those of the positions are (2 n + 1) / 65535 of the range;
// - the bytes of the directions are 2 n / 255 - 1.
void XBDrawState::UpdateCodec(uint32_t ZeroFmt) {
    static constexpr uint32_t PACKED = ZERO_FORMAT_PACKED_UV | ZERO_FORMAT_PACKED_POSITION | ZERO_FORMAT_PACKED_NORMAL;
    ZeroFmt &= PACKED;
    if (!_bCodecDirty && _CodecFormat == ZeroFmt)
        return;
    static constexpr float SCALE[4] = {32767.0f, 32767.0f * 32.0f / 65535.0f, 32767.0f / 65535.0f, 32767.0f};
    static constexpr float OFFSET[4] = {0.0f, 16.0f / 65535.0f, 32768.0f / 65535.0f, 0.0f};
    _bCodecDirty = false;
    _CodecFormat = ZeroFmt;
    SurfaceConstants &s = Surface();
    for (int i = 0; i < 8; i++) {
        const uint32_t code = _Codec >> 2 * i & 3;
        s.uvScale[i] = ZeroFmt & ZERO_FORMAT_PACKED_UV ? SCALE[code] : 1.0f;
        s.uvOffset[i] = ZeroFmt & ZERO_FORMAT_PACKED_UV ? OFFSET[code] : 0.0f;
    }
    const bool position = (ZeroFmt & ZERO_FORMAT_PACKED_POSITION) != 0;
    s.position[0] = position ? _PositionRange * (65534.0f / 65535.0f) : 1.0f;
    s.position[1] = position ? _PositionRange * (1.0f / 65535.0f) : 0.0f;
    const bool packed[2] = {(ZeroFmt & ZERO_FORMAT_PACKED_NORMAL) != 0, position};
    for (int i = 0; i < 2; i++) {
        s.direction[2 * i] = packed[i] ? 2.0f : 1.0f;
        s.direction[2 * i + 1] = packed[i] ? -1.0f : 0.0f;
    }
}

void XBDrawState::UpdateTarget() {
    if (!_bTargetDirty)
        return;
    _bTargetDirty = false;
    gpu::Get().SetTarget(_pColor ? TextureOf(*_pColor) : 0, _pDepth ? TextureOf(*_pDepth) : 0);
    if (_pCovered && _pCovered == _pColor) {
        const Target target = GetTarget(*_pColor);
        gpu::Get().SetViewport({}, {0, _nCovered, target.nWidth, target.nHeight - 2 * _nCovered});
    }
}

// The first and the last lines of what is drawn to now will lie under something: from here on nothing is drawn there, until
// nLines is 0 again. They are black and without alpha
void XBDrawState::CoverLines(int nLines) {
    _pCovered = nullptr;
    _bTargetDirty = true;
    UpdateTarget();
    // The PS Vita's chip leaves out only whole tiles
    static constexpr int TILE = 32;
    if (!_pColor || nLines < TILE || _pColor->GetPixelHeight() % TILE)
        return;
    _nCovered = nLines / TILE * TILE;
    const int width = _pColor->GetPixelWidth(), height = _pColor->GetPixelHeight();
    for (int y : {0, height - _nCovered})
        gpu::Get().Clear(1, 0, 1.0f, 0, {0, y, width, _nCovered});
    _pCovered = _pColor;
    _bTargetDirty = true;
}

void XBDrawState::Clear(uint32_t Mask, ZeroColor Color, float Depth, uint32_t Stencil) {
    UpdateTarget();
    const uint32_t colour = Color.r | uint32_t(Color.g) << 8 | uint32_t(Color.b) << 16 | uint32_t(Color.a) << 24;
    gpu::Get().Clear(static_cast<uint8_t>(Mask), colour, Depth, static_cast<uint8_t>(Stencil));
}

// Tells what of the draw's data moves, and by which name it is found again in the next step's
void XBDrawState::Follow(uint32_t Blocks, const XBRenderCookie &Cookie, const XBShader *pShader) {
    // What goes farther in one step was put there: 120 m a second for things, 45 for people, and on the screen (in its
    // 640 x 480 units) a quarter of the width
    constexpr float FAR = 4.0f, FAR_PERSON = 1.5f, FAR_ON_SCREEN = 160.0f;
    // The same for what stood still or went slowly before: it does not start with so much
    constexpr float LEAP = 1.0f, LEAP_PERSON = 0.5f, LEAP_ON_SCREEN = 24.0f;
    const auto hash = [this](std::initializer_list<uint64_t> values) {
        uint64_t h = 0xcbf29ce484222325 ^ _nView;
        for (uint64_t v : values)
            h = (h ^ v ^ v >> 29) * 0x9e3779b97f4a7c15, h ^= h >> 32;
        return h;
    };
    auto &device = gpu::Get();
    const uint64_t look = hash({_Draw.texture[0], reinterpret_cast<uintptr_t>(pShader->_pVSH), reinterpret_cast<uintptr_t>(pShader->_pPSH)});
    const uint64_t owner = _Owner;
    if (Blocks & 1u << FRAME)
        device.Follow({.key = hash({1, _bMainView, _pColor ? _pColor->GetTexture() : 0}), .kind = gpu::Moving::View,
                .at = _Draw.uniform[FRAME], .bytes = offsetof(FrameConstants, screenTexture), .main = _bMainView});
    if (Blocks & 1u << SURFACE && !_bStepped)
        device.Follow({.key = hash({2, owner, look, _Draw.count}), .kind = gpu::Moving::Values,
                .inputs = sizeof _Surface.scroll / 16, .group = offsetof(SurfaceConstants, scroll) / 16,
                .at = _Draw.uniform[SURFACE], .bytes = sizeof _Surface});
    if (Blocks & 1u << OBJECTS)
        device.Follow({.key = hash({3, owner, owner ? reinterpret_cast<uintptr_t>(Cookie._pPlace.get()) : look, owner ? 0 : _Draw.count, static_cast<uint64_t>(_nObjects)}),
                .kind = _nObjects == 3 ? gpu::Moving::Rigid : gpu::Moving::Skin, .at = _Draw.uniform[OBJECTS],
                .bytes = static_cast<uint32_t>(sizeof(ZeroVector4)) * static_cast<uint32_t>(_nObjects),
                .limit = !_bMainView ? FAR_ON_SCREEN : _nObjects == 3 ? FAR : FAR_PERSON,
                .leap = !_bMainView ? LEAP_ON_SCREEN : _nObjects == 3 ? LEAP : LEAP_PERSON});
    if (_Held != gpu::Held::None && Blocks & 1u << OBJECTS && _nObjects == 3)
        device.Follow(gpu::Held{_Held, _Draw.uniform[OBJECTS]});
    const bool screen = (Cookie._ZeroFmt[0] & ZERO_FORMAT_POSITION4) != 0;
    if (_pPlaces) {
        gpu::Anchor a;
        a.half[0] = _Width * _Wide * 0.5f;
        a.half[1] = _Height * _Tall * 0.5f;
        const auto add = [&](const ZeroVector3 &place) {
            a.place[0] = place.x;
            a.place[1] = place.y;
            a.place[2] = place.z;
            device.Follow(a);
        };
        if (screen && _Draw.vertices[0] == gpu::kStream) {
            a.stride = static_cast<uint16_t>(Cookie._Stride[0]);
            a.count = static_cast<uint16_t>(_nPlaceVertices ? _nPlaceVertices : _Draw.count);
            for (int i = 0; i < _nPlaces; i++) {
                a.at = _Draw.vertexOffset[0] + static_cast<uint32_t>(i) * a.count * a.stride;
                add(_pPlaces[i]);
            }
        } else if (!screen && !_bMainView && Blocks & 1u << OBJECTS && _nObjects == 3) {
            // A text: its matrix has the place on the screen
            a.at = _Draw.uniform[OBJECTS] + 3 * sizeof(float);
            a.matrix = true;
            add(*_pPlaces);
        }
    }
    if (_Draw.vertices[0] != gpu::kStream || Cookie._bStill)
        return;
    const bool elements = !Cookie._Elements.empty();
    gpu::Moving m;
    m.kind = gpu::Moving::Vertices;
    m.key = hash({4, owner, look, elements ? 0 : _Draw.count, _Draw.layout});
    m.inputs = Cookie._bScreenUV ? 0x47 : 0x7;  // place, normal, colour
    m.group = Cookie._nElement;
    m.layout = _Draw.layout;
    m.stride = static_cast<uint16_t>(Cookie._Stride[0]);
    m.at = _Draw.vertexOffset[0];
    m.bytes = Cookie._pVB[0]->GetSize();
    m.leap = screen || !_bMainView ? LEAP_ON_SCREEN : LEAP;
    m.limit = screen || !_bMainView ? FAR_ON_SCREEN : FAR;
    m.grows = Cookie._bGrows;
    if (elements && Cookie._Elements.size() * Cookie._nElement * Cookie._Stride[0] == m.bytes)
        m.ids = device.FollowIds(Cookie._Elements.data(), Cookie._Elements.size());
    device.Follow(m);
}

bool XBDrawState::MakeRelative(const import::GpuPlace &Place, const ZeroVector4 *pNow, ZeroVector4 (&Rows)[3]) {
    // Still there, but for the rounding of its parents' matrices
    bool still = true;
    for (int i = 0; i < 3 && still; i++) {
        const float *row = Place.rest[i];
        const ZeroVector4 &now = pNow[i];
        still = std::fabs(now.x - row[0]) < 1e-4f && std::fabs(now.y - row[1]) < 1e-4f &&
                std::fabs(now.z - row[2]) < 1e-4f && std::fabs(now.w - row[3]) < 1e-3f;
    }
    if (still) {
        for (int i = 0; i < 3; i++)
            Rows[i].Set(i == 0 ? 1.0f : 0.0f, i == 1 ? 1.0f : 0.0f, i == 2 ? 1.0f : 0.0f, 0.0f);
        return true;
    }
    // Back to its origin (the place has no scale: the inverse is the transpose), then to where it is
    for (ZeroVector4 &out : Rows) {
        const ZeroVector4 &now = pNow[&out - Rows];
        float turn[3], at = now.w;
        for (int k = 0; k < 3; k++) {
            turn[k] = now.x * Place.rest[k][0] + now.y * Place.rest[k][1] + now.z * Place.rest[k][2];
            at -= turn[k] * Place.rest[k][3];
        }
        out.Set(turn[0], turn[1], turn[2], at);
    }
    return false;
}

// The PS Vita needs as long for the two questions about a pixel's alpha as for smoke or dust themselves
static int WithoutNeedless(int tested, const gpu::Draw &draw, const XBShader &shader) {
    // Mixed in by its alpha and writing nothing else, a pixel with less than half a level of it leaves the picture as it was
    const gpu::State &s = draw.state;
    const bool marks = s.stencil && (s.stencilPass != gpu::StencilOp::Keep || s.stencilFail != gpu::StencilOp::Keep ||
                                     s.stencilDepthFail != gpu::StencilOp::Keep);
    const bool nothing = s.blend && s.blendOp == gpu::BlendOp::Add && s.source == gpu::Factor::SrcAlpha &&
                         (s.destination == gpu::Factor::InvSrcAlpha || s.destination == gpu::Factor::One) && !s.depthWrite && !marks;
    // Where the texel has none the pixel has none either, and "above the limit" asks for that as well
    if (tested & 8 && (nothing || (tested & 7) == 1) && shader.HasFirstAlpha())
        tested &= ~8;
    if (nothing && (tested & 7) == 1 && !draw.alphaReference)
        tested &= ~7;
    return tested;
}

void XBDrawState::Draw(const ZeroRenderDescriptor &Desc, XBShader *pShader) {
    _bDrawn = false;
    const auto *cookie = static_cast<const XBRenderCookie *>(Desc.cookie);
    if (!cookie || !cookie->_nStreams || !pShader || !(_pColor || _pDepth))
        return;
    // The test of the pixel's alpha, 8: only texels that have an alpha are drawn (a texture stage's alpha kill), and 16:
    // the alpha written is 0, or (of a shine) nothing else is
    int tested = (_RStates[ZERO_RENDERSTATE_ALPHATESTENABLE] ? ToAlphaTest(_RStates[ZERO_RENDERSTATE_ALPHAFUNC]) : 0) |
                 (_bAlphaKill ? 8 : 0);
    if (tested && picture::g_Options.shortPrograms)
        tested = WithoutNeedless(tested, _Draw, *pShader);
    const bool glows = _Draw.state.writeMask == 8 && !tested && picture::g_Options.shortPrograms && pShader->IsShine();
    const int alphaTest = (_bHolesDone ? 0 : tested) | (_bAlphaZero || glows ? 16 : 0);
    uint32_t flats = 0;
    for (int i = 0; i < 4; i++)
        if (_pTextures[i] && _pTextures[i]->GetFlatNormal())
            flats |= 1u << i;
    const int flat = flats ? pShader->FirstTextureStage(flats) : 0;
    _bFlat = flat != 0;
    if (flat) {
        const float *mean = _pTextures[flat - 1]->GetFlatNormal();
        if (!std::equal(mean, mean + 2, _Surface.position + 2)) {
            std::copy_n(mean, 2, _Surface.position + 2);
            Touch(SURFACE);
        }
    }
    const bool even = picture::g_Options.evenLight && flat == 4 && pShader->HasEven() && cookie->IsEven(Desc);
    _Draw.program = pShader->GetProgram(alphaTest, even ? XBShader::EVEN : flat);
    if (!_Draw.program)
        return;
    UpdateTarget();
    const uint32_t format = cookie->_nStreams > 1 ? cookie->_ZeroFmt[0] | cookie->_ZeroFmt[1] : cookie->_ZeroFmt[0];
    UpdateCodec(format);
    if (format & ZERO_FORMAT_POSITION4)
        UpdateScreen(cookie->_bWholeScreen);
    auto &device = gpu::Get();
    _Draw.layout = cookie->_Layout;
    for (uint32_t i = 0; i < 2; i++) {
        _Draw.vertices[i] = 0;
        _Draw.vertexOffset[i] = 0;
        if (i < cookie->_nStreams)
            _Draw.vertices[i] = cookie->_pVB[i]->Bind(cookie->_Stride[i], _Draw.vertexOffset[i],
                    Desc.vertexCount * cookie->_Stride[i]);
    }
    _Draw.indices = 0;
    _Draw.first = 0;
    _Draw.count = Desc.vertexCount;
    if (cookie->_pIB && Desc.indexCount) {
        uint32_t offset;
        _Draw.indices = cookie->_pIB->Bind(2, offset, static_cast<uint32_t>(Desc.indexCount) * 2);
        _Draw.first = offset / 2;
        _Draw.count = static_cast<uint32_t>(Desc.indexCount);
    }
    _Draw.state.topology = ToTopology(Desc.primitive);
    for (size_t i = 0; i < 4; i++)
        _Draw.texture[i] = _pTextures[i] ? TextureOf(*_pTextures[i]) : 0;
    _Draw.texture[4] = _nCube;
    const auto update = [&](Block block, const void *data, size_t bytes) {
        if (!(_Dirty & 1u << block))
            return;
        // A block with the same numbers again: draws that have nothing else apart become one (Device::Add)
        std::vector<unsigned char> &sent = _Sent[block];
        const auto *from = static_cast<const unsigned char *>(data);
        if (!device.Following() && sent.size() == bytes && !std::memcmp(sent.data(), from, bytes))
            return;
        sent.assign(from, from + bytes);
        _Draw.uniform[block] = device.Uniform(data, bytes);
    };
    update(FRAME, &_Frame, sizeof _Frame);
    update(LIGHTING, &_Lighting, sizeof _Lighting);
    update(SURFACE, &_Surface, sizeof _Surface);
    ZeroVector4 rows[3];
    const bool placed = cookie->_pPlace && _nObjects == 3;
    if (placed)
        MakeRelative(*cookie->_pPlace, _Objects, rows);
    const ZeroVector4 *objects = placed ? rows : _Objects;
    if (_nObjects == 3 && (_Sent[OBJECTS].size() != sizeof rows || std::memcmp(_Sent[OBJECTS].data(), objects, sizeof rows)))
        Touch(OBJECTS);  // the draw before had the same object, but not the same place
    update(OBJECTS, objects, sizeof(ZeroVector4) * static_cast<size_t>(_nObjects));
    if (device.Following())
        Follow(_Dirty, *cookie, pShader);
    _Dirty = 0;
    device.Add(_Draw);
    if (XBFlatDraws::Get().IsChecking())
        XBFlatDraws::Get().Compare(_Draw, *cookie);
    _bDrawn = true;
    _nPrimitives += cookie->_PrimCount;
}

}  // namespace fswth

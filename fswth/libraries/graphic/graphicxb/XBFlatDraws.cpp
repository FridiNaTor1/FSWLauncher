#include "fswth/libraries/graphic/graphicxb/XBFlatDraws.h"

#include <algorithm>
#include <cstring>

#include "engine/platform/log.h"
#include "fswth/libraries/graphic/graphicxb/XBKnownDraws.h"
#include "fswth/libraries/graphic/graphicxb/XBRenderCooky.h"
#include "fswth/libraries/graphic/graphicxb/XBSurface.h"
#include "fswth/libraries/graphic/graphicxb/XBVertexBuffer.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/runtime/picture.h"

namespace fswth {

using namespace fsw;

XBFlatDraws XBFlatDraws::s_Flat;

void XBFlatDraws::Begin() {
    const gpu::Device &device = gpu::Get();
    if (_bCheck != XBKnownDraws::Get()._bCheck)  // a second thread that draws reads it (XBTwoLists)
        _bCheck = !_bCheck;
    _bOn = (picture::g_Options.knownDraws || _bCheck) && !device.Following() && device.CanKeep();
    _nKinds = 0;
    _nColours = 0;
    _Expected.clear();
    _ExpectedDraws.clear();
    _nCompared = 0;
}

const XBFlatDraws::Kind *XBFlatDraws::Find(const ZeroMaterial &Material) {
    if (!_bOn)
        return nullptr;
    const XBVideo &video = *XBVideo::GetVideo();
    const XBDrawState &state = video._State;
    if (state._bTargetDirty)
        return nullptr;
    for (int i = _nKinds; i-- > 0;) {
        const Kind &kind = _Kinds[i];
        if (kind.pMaterial == &Material && kind.pTarget == state._pColor && kind.settings == video._nSettings &&
                kind.tweak == video._TweakColor && kind.paint == Material._Diffuse)
            return &kind;
    }
    return nullptr;
}

void XBFlatDraws::Learn(const ZeroMaterial &Material, bool bText) {
    const XBVideo &video = *XBVideo::GetVideo();
    const XBDrawState &state = video._State;
    const gpu::Draw &draw = state._Draw;
    // (What covers the screen from side to side is drawn with another scale: XBDrawState::UpdateScreen)
    if (!_bOn || Find(Material) || !state._bDrawn || state._bWhole || state._bFlat || _nKinds == MOST_KINDS ||
            draw.vertices[0] != gpu::kStream || draw.vertices[1])
        return;
    gpu::Device &device = gpu::Get();
    gpu::Setup setup = draw;
    setup.own = setup.texture[0] ? 0 : -1;
    setup.texture[0] = 0;
    if (bText)
        setup.state.topology = gpu::Topology::Quads;
    gpu::Source source;
    source.vertices[0] = gpu::kStream;
    source.layout = draw.layout;
    Kind &kind = _Kinds[_nKinds];
    kind = {&Material, state._pColor, Material._Diffuse, video._TweakColor, video._nSettings, {},
            {draw.texture[1], draw.texture[2], draw.texture[3]}, -1};
    kind.draw.setup = device.Keep(setup);
    kind.draw.source = device.Keep(source);
    kind.draw.uniform = draw.uniform;
    kind.draw.texture = draw.texture[0];
    if (!kind.draw.setup || !kind.draw.source)
        return;
    if (bText) {
        kind.surface = _nKinds;
        _Surfaces[_nKinds] = state._Surface;
    }
    _nKinds++;
}

uint32_t XBFlatDraws::GetTexture(const Kind &Kind, const ZeroTexGroup &Group) {
    XBSurface *surfaces[4];
    for (int i = 0; i < 4; i++)
        surfaces[i] = static_cast<XBSurface *>(Group._pTextures[i]);
    if (!surfaces[0] || surfaces[0]->GetFlatNormal() || XBSurface::IsLinearFormat(surfaces[0]->GetPixelFormatIndex()))
        return 0;
    for (int i = 1; i < 4; i++)
        if ((surfaces[i] ? surfaces[i]->GetTexture() : 0) != Kind.others[i - 1])
            return 0;
    return surfaces[0]->GetTexture();
}

void *XBFlatDraws::AddCorners(uint32_t nCount, uint32_t nStride, uint32_t &nFirst) {
    const size_t bytes = size_t{nCount} * nStride;
    if (_bCheck) {
        nFirst = static_cast<uint32_t>(_Expected.size());
        _Expected.resize(_Expected.size() + bytes);
        return &_Expected[nFirst];
    }
    uint32_t offset;
    uint8_t *corners = gpu::Get().Vertices(bytes, nStride, offset);
    nFirst = offset / nStride;
    return corners;
}

void XBFlatDraws::Add(const gpu::KeptDraw &Draw) {
    _nFlat++;
    if (_bCheck)
        _ExpectedDraws.push_back(Draw);
    else
        gpu::Get().Add(Draw, false);
}

void XBFlatDraws::Draw(const Kind &Kind, uint32_t nFirst, uint32_t nCount, uint32_t nTexture) {
    gpu::KeptDraw draw = Kind.draw;
    draw.first = nFirst;
    draw.count = nCount;
    draw.texture = nTexture;
    Add(draw);
}

void XBFlatDraws::DrawText(const Kind &Kind, uint32_t nFirst, uint32_t nCount, float x, float y, ZeroColor Color) {
    gpu::Device &device = gpu::Get();
    gpu::KeptDraw draw = Kind.draw;
    draw.first = nFirst;
    draw.count = nCount;
    const float rows[3][4] = {{1.0f, 0.0f, 0.0f, x}, {0.0f, 1.0f, 0.0f, y}, {0.0f, 0.0f, 1.0f, 0.0f}};
    draw.uniform[XBDrawState::OBJECTS] = device.Uniform(rows, sizeof rows);
    const auto last = _Colours + _nColours;
    const auto known = std::find_if(_Colours, last, [&](const TextColour &c) { return c.kind == &Kind && c.colour == Color; });
    if (known != last) {
        draw.uniform[XBDrawState::SURFACE] = known->at;
    } else {
        SurfaceConstants &surface = _Surfaces[Kind.surface];
        const unsigned char channels[4] = {Color.r, Color.g, Color.b, Color.a};
        for (int i = 0; i < 4; i++)
            surface.param[1][i] = static_cast<float>(channels[i]) * (1.0f / 255.0f);
        draw.uniform[XBDrawState::SURFACE] = device.Uniform(&surface, sizeof surface);
        if (_nColours < MOST_COLOURS)
            _Colours[_nColours++] = {&Kind, Color, draw.uniform[XBDrawState::SURFACE]};
    }
    Add(draw);
}

void XBFlatDraws::Compare(const gpu::Draw &Draw, const XBRenderCookie &Cookie) {
    if (_nCompared == _ExpectedDraws.size())
        return;
    const gpu::KeptDraw &expected = _ExpectedDraws[_nCompared++];
    const gpu::Device &device = gpu::Get();
    gpu::Setup setup = device.Kept().setups[expected.setup], now = Draw;
    const bool text = setup.state.topology == gpu::Topology::Quads;
    if (setup.own >= 0)
        setup.texture[0] = expected.texture, setup.own = -1;
    if (text)
        setup.state.topology = gpu::Topology::Triangles;
    const auto same = [&](XBDrawState::Block block, size_t from, size_t bytes) {
        return !std::memcmp(device.Uniforms() + expected.uniform[block] + from, device.Uniforms() + Draw.uniform[block] + from, bytes);
    };
    // (nothing but the texts' program reads a text's colour)
    static constexpr size_t colour = offsetof(SurfaceConstants, param) + sizeof(float[4]);
    const char *wrong = nullptr;
    if (!(setup == now))
        wrong = "setup";
    else if (device.Kept().sources[expected.source].layout != Draw.layout)
        wrong = "layout";
    else if (Cookie._pVB[0]->GetSize() != expected.count * Cookie._Stride[0] || std::memcmp(&_Expected[expected.first], Cookie._pVB[0]->GetData(), Cookie._pVB[0]->GetSize()))
        wrong = "corners";
    else if (!(text ? same(XBDrawState::FRAME, offsetof(FrameConstants, clipRow), sizeof FrameConstants::clipRow)
                    : same(XBDrawState::FRAME, offsetof(FrameConstants, pixel), sizeof FrameConstants::pixel)))
        wrong = "camera";
    else if (!same(XBDrawState::SURFACE, 0, colour) || !same(XBDrawState::SURFACE, colour + 16, sizeof(SurfaceConstants) - colour - 16) ||
             (text && !same(XBDrawState::SURFACE, colour, 16)))
        wrong = "constants";
    else if (text && !same(XBDrawState::OBJECTS, 0, sizeof(float[3][4])))
        wrong = "place";
    if (!wrong)
        return;
    if (_nWrong++ < 20)
        log::print("a flat draw isn't what was expected: %s", wrong);
}

bool XBFlatDraws::Report() const {
    if (_nFlat)
        log::print("flat draws: %llu, wrong: %llu", static_cast<unsigned long long>(_nFlat), static_cast<unsigned long long>(_nWrong));
    return !_nWrong;
}

}  // namespace fswth

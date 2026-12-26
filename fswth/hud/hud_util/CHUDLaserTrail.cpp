#include "fswth/hud/hud_util/CHUDLaserTrail.h"

#include <algorithm>
#include <bit>
#include <vector>

#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/libraries/graphic/graphicxb/XBRenderCooky.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/PhysicsManager.h"

namespace fswth {

const unsigned int CHUDLaserTrail::LINE_ARRAY_SIZE_LOG2 = 8;
const unsigned int CHUDLaserTrail::LINE_ARRAY_SIZE = 1u << 8;
const unsigned int CHUDLaserTrail::LINE_ARRAY_MASK = (1u << 8) - 1;
[[maybe_unused]] static const float DEFAULT_DECAY_RATIO = 0.965f;
[[maybe_unused]] static ZeroMaterial *s_pMaterial;

[[maybe_unused]] static ZeroMaterial *GetMaterial() {
    if (!s_pMaterial) {
        s_pMaterial = ZeroVideo::GetVideo()->CreateMaterial(
                ZeroMaterialDesc(CRC("CHUDLineTracerMaterial"), AttribData(0xd4u), 0, nullptr, 0));
        static ZeroRenderState states[6] = {ZeroRenderState(ZERO_RENDERSTATE_LINEWIDTH, 0x40000000u),
                ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 770), ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 771),
                ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_ZBIAS, 4),
                ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
        s_pMaterial->SetStateGroup(ZeroStateGroup::Create(0xd4, states, g_TexStatesVColor, nullptr, nullptr, nullptr));
    }
    return s_pMaterial;
}

void CHUDLaserTrail::Cleanup() {
    if (s_pMaterial)
        s_pMaterial->Release();
    s_pMaterial = nullptr;
}

void CHUDLaserTrail::Clear() {
    _Alpha = 1.0f;
    _DecayRatio = DEFAULT_DECAY_RATIO;
    _CleanThresh = -1.01f;
    Reset();
    _bBreak = false;
    UpdateMaxLen();
}

// Every line is drawn three times, a pixel apart, as two crossing lines; older ones fade.
void CHUDLaserTrail::Submit(ZeroCamera *pCam) {
    static const float scale = 0.995f;
    if (!GetLineCount() || _Alpha == 0.0f)
        return;
    ZeroMaterial *pMaterial = GetMaterial();
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    const ZeroMatrix identity = GetIdentityMatrix();
    pVideo->SetMatrices(&identity, 1);
    ZeroRenderDescriptor desc;
    desc.format = 0x11;
    desc.primitive = ZERO_PRIMITIVE_LINELIST;
    desc.vertexCount = GetLineCount() * 12;
    desc.indexCount = 0;
    ZeroVertexRecord rec;
    desc.Lock(1, rec);
    // Between two steps the light draws on along its way and what it has drawn stays where it is, only paler. By their order the
    // lines would all move on to the next one's place, straight across the ring, which shrank and grew with every step.
    XBRenderCookie &cookie = XBRenderCookie::BeginElements(desc, 12);
    cookie._bGrows = true;
    std::vector<ZeroVector3> places;
    float alpha = _Alpha;
    unsigned int i = _HeadIdx;
    do {
        i = GetPrev(i);
        const CLine &line = _Lines[i];
        cookie.AddElement(this, i ^ std::bit_cast<unsigned int>(line._P_[1].x) * 31u ^ std::bit_cast<unsigned int>(line._P_[1].z));
        ZeroVector4 p[2] = {pVideo->CalcWorldToScreen(line._P_[0]), pVideo->CalcWorldToScreen(line._P_[1])};
        p[0].z *= scale;
        p[1].z *= scale;
        ZeroColor color[2] = {line._Color[0], line._Color[1]};
        for (ZeroColor &c : color)
            c.a = static_cast<unsigned char>(static_cast<float>(c.a) * alpha);
        for (int offset = -1; offset < 2; offset++) {
            const float o = static_cast<float>(offset);
            for (const float side : {-o, o})
                for (int k = 0; k < 2; k++) {
                    rec.AddVertexPos(p[k].x + o, p[k].y, p[k].z + side, p[k].w);
                    rec.AddVertexColor(color[k]);
                    places.push_back(line._P_[k]);
                }
        }
        alpha *= _DecayRatio;
    } while (i != _TailIdx);
    desc.Unlock();
    const HUDUtil::PlaceMark mark(places.data(), static_cast<int>(places.size()), 1);
    pVideo->Render(desc, pMaterial);
}

void CHUDLaserTrail::LineTo(const ZeroVector3 &Pos, ZeroColor Color) {
    if (GetLineCount() >= _MaxLen)
        _TailIdx = (_HeadIdx - _MaxLen) & LINE_ARRAY_MASK;
    CLine &line = _Lines[_HeadIdx];
    if (_bBreak) {
        line._P_[0] = Pos;
        line._Color[0] = Color;
        _LastPos = Pos;
        _bBreak = false;
    } else {
        line._P_[0] = _LastPos;
        line._Color[0] = _LastColor;
    }
    line._P_[1] = Pos;
    line._Color[1] = Color;
    _LastLastPos = _LastPos;
    _LastPos = Pos;
    _LastColor = Color;
    _HeadIdx = GetNext(_HeadIdx);
}

void CHUDLaserTrail::LineToClean(const ZeroVector3 &Pos, ZeroColor Color) {
    if (_CleanThresh > -1.0f && GetLineCount() > 1) {
        const float last = (_LastPos - _LastLastPos).GetLength(), following = (Pos - _LastPos).GetLength();
        if (last >= 0.001f && following >= 0.001f && (following * _CleanThresh <= last || last * _CleanThresh <= following)) {
            _LastLastPos = _LastPos;
            _LastPos = Pos;
            _LastColor = Color;
            return;
        }
    }
    LineTo(Pos, Color);
}

void CHUDLaserTrail::Reset() {
    _LastPos.x = 0.0f;
    _LastPos.y = 0.0f;
    _LastPos.z = 0.0f;
    _LastLastPos.x = 0.0f;
    _LastLastPos.y = 0.0f;
    _HeadIdx = 0;
    _TailIdx = 0;
    _LastLastPos.z = 0.0f;
    _LastColor.b = 0;
    _LastColor.g = 0;
    _LastColor.r = 0;
    _LastColor.a = 0;
    _bBreak = true;
}

void CHUDLaserTrail::AddBreak() {
    _bBreak = true;
}

void CHUDLaserTrail::MoveToIntersect(const ZeroVector3 &Begin, const ZeroVector3 &End, ZeroColor NearColor, ZeroColor FarColor) {
    ZeroVector3 pos;
    ZeroColor color;
    CalcIntersect(Begin, End, NearColor, FarColor, pos, color);
    MoveTo(pos, color);
}

void CHUDLaserTrail::LineToIntersect(const ZeroVector3 &Begin, const ZeroVector3 &End, ZeroColor NearColor, ZeroColor FarColor) {
    ZeroVector3 pos;
    ZeroColor color;
    CalcIntersect(Begin, End, NearColor, FarColor, pos, color);
    LineTo(pos, color);
}

void CHUDLaserTrail::LineToCleanIntersect(const ZeroVector3 &Begin, const ZeroVector3 &End, ZeroColor NearColor, ZeroColor FarColor) {
    ZeroVector3 pos;
    ZeroColor color;
    CalcIntersect(Begin, End, NearColor, FarColor, pos, color);
    LineToClean(pos, color);
}

void CHUDLaserTrail::CalcIntersect(const ZeroVector3 &Begin, const ZeroVector3 &End, ZeroColor NearColor, ZeroColor FarColor,
        ZeroVector3 &outPos, ZeroColor &outColor) {
    static const float SURFACE_DELTA = 0.0f;
    ZeroVector3 pos, normal;
    float t = 1.0f;
    if (!CPhysicsManager::Get().TraceLine(Begin, End, &pos, &normal, &t)) {
        outPos = End;
        outColor = FarColor;
        return;
    }
    outPos = pos + normal * SURFACE_DELTA;
    ZeroColorValue color = ZeroColorValue(NearColor) * (1.0f - t) + ZeroColorValue(FarColor) * t;
    outColor = ZeroColor(static_cast<unsigned char>(color.r * 255.0f), static_cast<unsigned char>(color.g * 255.0f),
            static_cast<unsigned char>(color.b * 255.0f), static_cast<unsigned char>(color.a * 255.0f));
}

void CHUDLaserTrail::UpdateMaxLen() {
    unsigned int length = 0;
    for (float alpha = _Alpha; alpha > 1.0f / 255.0f && length < 0xff; alpha *= _DecayRatio)
        length++;
    _MaxLen = std::max(length, 1u);
}

CHUDLaserTrail::CHUDLaserTrail() {
    Clear();
}

void CHUDLaserTrail::MoveTo(const ZeroVector3 &Pos, ZeroColor Color) {
    _LastLastPos = _LastPos;
    _LastPos = Pos;
    _LastColor = Color;
}

void CHUDLaserTrail::SetAlpha(float value) {
    _Alpha = value;  // inlined
}

float CHUDLaserTrail::GetAlpha() const {
    return _Alpha;  // inlined
}

void CHUDLaserTrail::SetDecayRatio(float value) {
    _DecayRatio = value;  // inlined
}

float CHUDLaserTrail::GetDecayRatio() const {
    return _DecayRatio;  // inlined
}

void CHUDLaserTrail::SetCleanThresh(float value) {
    _CleanThresh = value;  // inlined
}

float CHUDLaserTrail::GetCleanThresh() const {
    return _CleanThresh;  // inlined
}

unsigned int CHUDLaserTrail::GetLineCount() const {
    return (_HeadIdx - _TailIdx) & LINE_ARRAY_MASK;
}

unsigned int CHUDLaserTrail::GetNext(unsigned int i) {
    return (i + 1) & LINE_ARRAY_MASK;
}

unsigned int CHUDLaserTrail::GetPrev(unsigned int i) {
    return (i - 1) & LINE_ARRAY_MASK;
}

}  // namespace fswth

#include "fswth/hud/hud_util/CHUDFrame.h"

#include <algorithm>
#include <cmath>

#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVideo.h"

namespace fswth {

[[maybe_unused]] static ZeroRenderState g__renderStatesZDisable[9] = {ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 770), ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 771), ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_LIGHTING, 0), ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static constexpr int MAX_QUADS = 9;

ZeroMaterial *CHUDFrame::s_pLineZDisableMaterial;
ZeroRenderDescriptor *CHUDFrame::s_pDesc;

ZeroMaterial *CHUDFrame::GetLineZDisableMaterial() {
    return s_pLineZDisableMaterial;
}

void CHUDFrame::Setup() {
    s_pDesc = new ZeroRenderDescriptor;
    s_pLineZDisableMaterial = ZeroVideo::GetVideo()->CreateMaterial(ZeroMaterialDesc(CRC("HudNoZMtl"), AttribData(0xf0u), 0, nullptr, 0));
    s_pLineZDisableMaterial->SetStateGroup(ZeroStateGroup::Create(0xf0, g__renderStatesZDisable, g_TexStatesVColor, nullptr, nullptr, nullptr));
}

void CHUDFrame::Cleanup() {
    delete s_pDesc;
    s_pDesc = nullptr;
    if (s_pLineZDisableMaterial)
        s_pLineZDisableMaterial->Release();
    s_pLineZDisableMaterial = nullptr;
}

void CHUDFrame::Update(float dt) {
    const auto move = [dt](float &value, float target, float speed) {
        const float step = std::fabs(speed) * dt, way = target - value;
        value = std::fabs(step) < std::fabs(way) ? (way < 0.0f ? -1.0f : 1.0f) * step + value : target;
    };
    move(_Area.p0.x, _AreaTarget.p0.x, _AreaSpeed.p0.x);
    move(_Area.p0.y, _AreaTarget.p0.y, _AreaSpeed.p0.y);
    move(_Area.p1.x, _AreaTarget.p1.x, _AreaSpeed.p1.x);
    move(_Area.p1.y, _AreaTarget.p1.y, _AreaSpeed.p1.y);
    move(_Alpha, _AlphaTarget, _AlphaSpeed);
}

// A plain background and, on it, four corner angles
void CHUDFrame::Submit(ZeroCamera *pCam, ZeroPoint<float> CornerDims, float CornerThickness, ZeroColor BackColor, ZeroColor CornerColor) {
    BackColor.a = static_cast<unsigned char>(std::clamp(static_cast<float>(BackColor.a) * _Alpha, 0.0f, 255.0f));
    const float width = _Area.p1.x - _Area.p0.x, height = _Area.p1.y - _Area.p0.y;
    if (width < 1.0f || height < 1.0f)
        return;
    s_pDesc->primitive = ZERO_PRIMITIVE_TRIANGLELIST;
    s_pDesc->format = 0x11;
    s_pDesc->vertexCount = MAX_QUADS * 6;
    ZeroVertexRecord rec;
    s_pDesc->Lock(1, rec);
    int count = 0;
    const auto quad = [&](float x0, float y0, float x1, float y1, ZeroColor color) {
        const float corners[6][2] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y0}, {x1, y1}, {x0, y1}};
        for (const float (&corner)[2] : corners) {
            rec.AddVertexPos(corner[0], corner[1], 1.0f, 1.0f);
            rec.AddVertexColor(color);
        }
        count++;
    };
    const ZeroPoint<float> p0 = _Area.p0, p1 = _Area.p1;
    if (BackColor.a)
        quad(p0.x, p0.y, p1.x, p1.y, BackColor);
    const float h = CornerThickness * 0.5f;
    CornerColor.a = static_cast<unsigned char>(std::clamp(static_cast<float>(CornerColor.a) * _Alpha, 0.0f, 255.0f));
    if (CornerColor.a && CornerDims.x >= 1.0f && CornerDims.y >= 1.0f && h >= 0.5f) {
        const float cx = std::min(CornerDims.x, width * 0.5f), cy = std::min(CornerDims.y, height * 0.5f);
        quad(p0.x - h, p0.y - h, p0.x + cx, p0.y + h, CornerColor);
        quad(p0.x - h, p0.y + h, p0.x + h, p0.y + cy, CornerColor);
        quad(p1.x - cx, p0.y - h, p1.x + h, p0.y + h, CornerColor);
        quad(p1.x - h, p0.y + h, p1.x + h, p0.y + cy, CornerColor);
        quad(p0.x - h, p1.y - h, p0.x + cx, p1.y + h, CornerColor);
        quad(p0.x - h, p1.y - cy, p0.x + h, p1.y - h, CornerColor);
        quad(p1.x - cx, p1.y - h, p1.x + h, p1.y + h, CornerColor);
        quad(p1.x - h, p1.y - cy, p1.x + h, p1.y - h, CornerColor);
    }
    s_pDesc->Unlock();
    if (!count)
        return;
    if (count != MAX_QUADS)
        s_pDesc->Resize(count * 6, 0);
    ZeroVideo::GetVideo()->SetMatrices(&GetIdentityMatrix(), 1);
    ZeroVideo::GetVideo()->Render(*s_pDesc, s_pLineZDisableMaterial);
}

void CHUDFrame::SetArea(const ZeroArea<float> &A, float time) {
    _AreaTarget = A;
    if (time > 0.0001f) {
        const float rate = 1.0f / time;
        _AreaSpeed.p0.x = std::fabs(_AreaTarget.p0.x - _Area.p0.x) * rate;
        _AreaSpeed.p0.y = std::fabs(_AreaTarget.p0.y - _Area.p0.y) * rate;
        _AreaSpeed.p1.x = std::fabs(_AreaTarget.p1.x - _Area.p1.x) * rate;
        _AreaSpeed.p1.y = std::fabs(_AreaTarget.p1.y - _Area.p1.y) * rate;
        return;
    }
    _Area = _AreaTarget;
    _AreaSpeed = ZeroArea<float>(0.0f, 0.0f, 0.0f, 0.0f);
}

CHUDFrame::CHUDFrame() {
    Clear();
}

void CHUDFrame::Clear() {
    _Area = _AreaTarget = _AreaSpeed = ZeroArea<float>(0.0f, 0.0f, 0.0f, 0.0f);
    _Alpha = _AlphaTarget = 1.0f;
    _AlphaSpeed = 0.0f;
}

void CHUDFrame::SetAlpha(float alpha, float time) {
    _AlphaTarget = alpha;
    if (time > 0.0001f) {
        _AlphaSpeed = std::fabs(_AlphaTarget - _Alpha) * (1.0f / time);
    } else {
        _Alpha = _AlphaTarget;
        _AlphaSpeed = 0.0f;
    }
}

}  // namespace fswth

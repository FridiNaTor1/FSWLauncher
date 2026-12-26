#include "fswth/hud/hud_util/CHUDIconPanel.h"

#include <cmath>

#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVector2.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/ui/UIIconImage.h"

namespace fswth {

ZeroRenderDescriptor *CHUDIconPanel::s_lpStaticDesc;

// The original fills the record in each Submit
static void DrawFan(const ZeroVector3 *corners, const ZeroVector2 *uvs, const ZeroColor *colors, int count, ZeroMaterial *pMaterial) {
    ZeroRenderDescriptor &desc = *CHUDIconPanel::s_lpStaticDesc;
    desc.vertexCount = count;
    ZeroVertexRecord rec;
    desc.Lock(1, rec);
    for (int i = 0; i < count; i++) {
        rec.AddVertexPos(corners[i].x, corners[i].y, corners[i].z);
        rec.AddVertexColor(colors[i]);
        rec.AddVertexUVCompressed(uvs[i].x, uvs[i].y);
    }
    desc.Unlock();
    ZeroVideo::GetVideo()->Render(desc, pMaterial);
}

bool CHUDIconPanel::Load(const char *BitmapFilename) {
    if (BitmapFilename && *BitmapFilename) {
        if (_pUIIconImage)
            _pUIIconImage->Release();
        _pUIIconImage = CUIIconImage::CreateUIIconImage(CRC(BitmapFilename));
    }
    if (!s_lpStaticDesc) {
        s_lpStaticDesc = new ZeroRenderDescriptor;
        s_lpStaticDesc->primitive = ZERO_PRIMITIVE_TRIANGLEFAN;
        s_lpStaticDesc->format = 0x1000110;
        s_lpStaticDesc->_Codec = 0x50001;
        s_lpStaticDesc->vertexCount = 4;
    }
    return IsValid();
}

void CHUDIconPanel::Cleanup() {
    if (_pUIIconImage)
        _pUIIconImage->Release();
    _pUIIconImage = nullptr;
    delete s_lpStaticDesc;
    s_lpStaticDesc = nullptr;
}

void CHUDIconPanel::Submit(ZeroCamera *pCam, float z0, float y0, float z1, float y1, ZeroColor color, float x) {
    Submit(pCam, z0, y0, z1, y1, 0.0f, 1.0f, 0.0f, 1.0f, color, x);
}

void CHUDIconPanel::Submit(ZeroCamera *pCam, float z0, float y0, float z1, float y1, float u0, float u1, float v0,
        float v1, ZeroColor color, float x) {
    if (!_pUIIconImage)
        return;
    const ZeroVector3 corners[4] = {ZeroVector3(x, y0, z0), ZeroVector3(x, y1, z0), ZeroVector3(x, y1, z1), ZeroVector3(x, y0, z1)};
    const ZeroVector2 uvs[4] = {ZeroVector2(u0, v1), ZeroVector2(u0, v0), ZeroVector2(u1, v0), ZeroVector2(u1, v1)};
    const ZeroColor colors[4] = {color, color, color, color};
    DrawFan(corners, uvs, colors, 4, _pUIIconImage->_pMaterial);
}

void CHUDIconPanel::SubmitXZUV(ZeroCamera *pCam, ZeroArea<float> xz, ZeroArea<float> uv, ZeroColor color, float y) {
    if (!_pUIIconImage)
        return;
    const ZeroVector3 corners[4] = {ZeroVector3(xz.p0.x, y, xz.p0.y), ZeroVector3(xz.p1.x, y, xz.p0.y),
            ZeroVector3(xz.p1.x, y, xz.p1.y), ZeroVector3(xz.p0.x, y, xz.p1.y)};
    const ZeroVector2 uvs[4] = {ZeroVector2(uv.p0.x, uv.p0.y), ZeroVector2(uv.p1.x, uv.p0.y), ZeroVector2(uv.p1.x, uv.p1.y),
            ZeroVector2(uv.p0.x, uv.p1.y)};
    const ZeroColor colors[4] = {color, color, color, color};
    DrawFan(corners, uvs, colors, 4, _pUIIconImage->_pMaterial);
}

void CHUDIconPanel::SubmitViewCone(ZeroCamera *pCam, ZeroPoint<float> pos, float len, float angle, float width, ZeroColor color) {
    if (!_pUIIconImage)
        return;
    const float from = angle - width * 0.5f, to = width * 0.5f + angle;
    const ZeroVector3 corners[3] = {ZeroVector3(pos.x, pos.y, pos.y),
            ZeroVector3(std::sin(from) * len + pos.x, pos.y, pos.y - std::cos(from) * len),
            ZeroVector3(std::sin(to) * len + pos.x, pos.y, pos.y - std::cos(to) * len)};
    const ZeroVector2 uvs[3] = {ZeroVector2(0.0f, 0.0f), ZeroVector2(0.5f, 1.0f), ZeroVector2(1.0f, 0.5f)};
    const ZeroColor end(color.r, color.g, color.b, 0);
    const ZeroColor colors[3] = {color, end, end};
    DrawFan(corners, uvs, colors, 3, _pUIIconImage->_pMaterial);
}

CHUDIconPanel::CHUDIconPanel(const char *BitmapFilename) : CHUDIconPanel() {
    Load(BitmapFilename);
}

bool CHUDIconPanel::IsValid() {
    return _pUIIconImage != nullptr;
}

CHUDIconPanel::CHUDIconPanel() : _pUIIconImage(nullptr) {}

CHUDIconPanel::~CHUDIconPanel() {}

}  // namespace fswth

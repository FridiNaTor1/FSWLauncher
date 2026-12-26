#include "fswth/hud/hud_util/CHUDTrianglePanel.h"

#include <initializer_list>

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVector2.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/ui/UIIconImage.h"

namespace fswth {

ZeroRenderDescriptor *CHUDTrianglePanel::s_lpStaticDesc;

bool CHUDTrianglePanel::Load(const char *BitmapFilename) {
    if (BitmapFilename && *BitmapFilename) {
        if (_pUIIconImage)
            _pUIIconImage->Release();
        _pUIIconImage = CUIIconImage::CreateUIIconImage(CRC(BitmapFilename));
    }
    if (!s_lpStaticDesc) {
        s_lpStaticDesc = new ZeroRenderDescriptor;
        s_lpStaticDesc->primitive = ZERO_PRIMITIVE_TRIANGLELIST;
        s_lpStaticDesc->format = 0x1000110;
        s_lpStaticDesc->_Codec = 0x50001;
        s_lpStaticDesc->vertexCount = 3;
    }
    return IsValid();
}

void CHUDTrianglePanel::Cleanup() {
    delete s_lpStaticDesc;
    s_lpStaticDesc = nullptr;
    if (_pUIIconImage)
        _pUIIconImage->Release();
    _pUIIconImage = nullptr;
}

void CHUDTrianglePanel::Submit(ZeroCamera *pCam, const ZeroVector2 &posA, const ZeroVector2 &posB,
        const ZeroVector2 &posC, const ZeroVector2 &uvA, const ZeroVector2 &uvB, const ZeroVector2 &uvC,
        const ZeroColor &color, float z) {
    Submit(pCam, posA, posB, posC, uvA, uvB, uvC, color, color, color, z);
}

// Positions are parts of the screen, 0..1
void CHUDTrianglePanel::Submit(ZeroCamera *pCam, const ZeroVector2 &posA, const ZeroVector2 &posB,
        const ZeroVector2 &posC, const ZeroVector2 &uvA, const ZeroVector2 &uvB, const ZeroVector2 &uvC,
        const ZeroColor &colA, const ZeroColor &colB, const ZeroColor &colC, float z) {
    if (!_pUIIconImage)
        return;
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    const float width = static_cast<float>(pVideo->_Width), height = static_cast<float>(pVideo->_Height);
    ZeroVertexRecord rec;
    s_lpStaticDesc->Lock(1, rec);
    for (const ZeroVector2 *pPos : {&posA, &posB, &posC})
        rec.AddVertexPos(pPos->x * width, pPos->y * height, 0.0f);
    for (const ZeroColor *pColor : {&colA, &colB, &colC})
        rec.AddVertexColor(*pColor);
    for (const ZeroVector2 *pUV : {&uvA, &uvB, &uvC})
        rec.AddVertexUVCompressed(pUV->x, pUV->y);
    s_lpStaticDesc->Unlock();
    pVideo->Render(*s_lpStaticDesc, _pUIIconImage->_pMaterial2D);
}

CHUDTrianglePanel::CHUDTrianglePanel(const char *BitmapFilename) : CHUDTrianglePanel() {
    Load(BitmapFilename);
}

CHUDTrianglePanel::CHUDTrianglePanel() : _pUIIconImage(nullptr) {}

bool CHUDTrianglePanel::IsValid() {
    return _pUIIconImage != nullptr;
}

}  // namespace fswth

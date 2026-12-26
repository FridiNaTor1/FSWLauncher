#include "fswth/ui/UIIconImage.h"

#include "fswth/libraries/graphic/graphicxb/XBSurface.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroTree.h"
#include "fswth/libraries/zero/ZeroVideo.h"

namespace fswth {

ZeroTree<CUIIconImage *,CRC> CUIIconImage::_Database;

CUIIconImage *CUIIconImage::CreateUIIconImage(CRC filenameCRC) {
    if (auto *pNode = _Database.Find(filenameCRC)) {
        pNode->info->AddRef();
        return pNode->info;
    }
    CUIIconImage *pImage = new CUIIconImage(filenameCRC);
    _Database.Insert(pImage, filenameCRC);
    return pImage;
}

CUIIconImage::CUIIconImage(CRC BitmapFilenameCRC)
    : _BitmapFilenameCRC(BitmapFilenameCRC), _pMaterial(nullptr), _pMaterial2D(nullptr), _Width(0), _Height(0) {
    static ZeroRenderState renderStates[] = {ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0), ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1),
            ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
    static ZeroTextureStage surfaceStages0[] = {ZeroTextureStage(ZERO_TEXTURESTAGE_TEXTURETRANSFORMFLAGS, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_TEXCOORDINDEX, 0),
            ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 3), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 3), ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG1, 2),
            ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG2, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_COLOROP, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG1, 2),
            ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG2, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAOP, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2),
            ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    const ZeroTextureDesc textureDesc(pVideo->translucentIndex, 1);
    const CRC crcName(CalcLowerCRC(" cursor icon material", BitmapFilenameCRC.crc));
    ZeroSurface *pSurface = pVideo->UseSurface(BitmapFilenameCRC, textureDesc);
    if (!pSurface) {
        _pMaterial = pVideo->CreateMaterial(ZeroMaterialDesc(crcName, AttribData(0xf0u), 0, nullptr, 0));
        return;
    }
    _Width = pSurface->widthInPixels;
    _Height = pSurface->heightInPixels;
    _pMaterial = pVideo->CreateCustomMaterial(renderStates, surfaceStages0, nullptr, nullptr, nullptr);
    _pMaterial2D = pVideo->CreateCustomMaterial(renderStates, surfaceStages0, nullptr, nullptr, nullptr);
    ZeroSurface *surfaces[4] = {pSurface, nullptr, nullptr, nullptr};
    ZeroTexGroup *pTexGroup = ZeroTexGroup::Create(surfaces, 1);
    _pMaterial->AttachShader(9, 0xf);
    _pMaterial2D->AttachShader(0x20, 0xf);
    _pMaterial->SetTexGroup(pTexGroup);
    _pMaterial2D->SetTexGroup(pTexGroup);
    pSurface->Release();
}

CUIIconImage::~CUIIconImage() {
    if (_pMaterial)
        _pMaterial->Release();
    if (_pMaterial2D)
        _pMaterial2D->Release();
    _Database.Remove(_BitmapFilenameCRC);
}

ZeroMaterial *CUIIconImage::GetMaterial() {
    return _pMaterial;  // inlined
}

ZeroMaterial *CUIIconImage::GetMaterial2D() {
    return _pMaterial2D;  // inlined
}

int CUIIconImage::GetWidth() const {
    return _Width;  // inlined
}

int CUIIconImage::GetHeight() const {
    return _Height;  // inlined
}

CUIIconImage::CUIIconImage() : CUIIconImage(CRC()) {}

}  // namespace fswth

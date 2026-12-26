#include "fswth/libraries/menu/controls/CUITexture.h"

#include <initializer_list>
#include <bit>

#include "fswth/libraries/menu/controls/CUIImage.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroTree.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/libraries/graphic/graphicxb/XBSurface.h"
#include "fswth/runtime/prompts.h"

namespace fswth {

float bias = 1.0f;
[[maybe_unused]] static int g_mipmapbiasIndex = 2;
ZeroTree<CUITexture *,CRC> CUITexture::_textureDatabase;
[[maybe_unused]] static ZeroRenderState renderStates[6] = {ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
[[maybe_unused]] static ZeroTextureStage surfaceStagesNoTile[4] = {ZeroTextureStage(ZERO_TEXTURESTAGE_COLOROP, 4),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAOP, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_MIPMAPLODBIAS,
        1065353216), ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
[[maybe_unused]] static ZeroTextureStage surfaceStagesTileU[5] = {ZeroTextureStage(ZERO_TEXTURESTAGE_COLOROP, 4),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAOP, 4),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MIPMAPLODBIAS, 1065353216), ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
[[maybe_unused]] static ZeroTextureStage surfaceStagesTileV[5] = {ZeroTextureStage(ZERO_TEXTURESTAGE_COLOROP, 4),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAOP, 4),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MIPMAPLODBIAS, 1065353216), ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
[[maybe_unused]] static ZeroTextureStage surfaceStagesTileUV[6] = {ZeroTextureStage(ZERO_TEXTURESTAGE_COLOROP, 4),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 1),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAOP, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_MIPMAPLODBIAS,
        1065353216), ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};

CUITexture *CUITexture::CreateTexture(CRC filename) {
    if (auto *node = _textureDatabase.Find(filename))
        return node->info;
    auto *pTexture = new CUITexture(filename);
    if (!pTexture->_isValid) {
        delete pTexture;
        return nullptr;
    }
    _textureDatabase.Insert(pTexture, filename);
    return pTexture;
}

void CUITexture::Cleanup() {
    for (auto *node = _textureDatabase.Minimum(); node; node = node->Next()) {
        delete node->info;
        node->info = nullptr;
    }
    _textureDatabase.RemoveAll();
}

CUITexture::CUITexture(CRC filename) : CUITexture() {
    _filename = filename;
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    ZeroTexGroup *const pButton = prompts::GetHUDPicture(filename);
    ZeroTextureDesc textureDesc(pVideo->translucentIndex, 1);
    textureDesc.wrap = true;
    ZeroSurface *pSurface = pButton ? nullptr : pVideo->UseSurface(filename, textureDesc);
    if (!pSurface && !pButton) {
        _isValid = false;
        return;
    }
    _width = pSurface ? pSurface->widthInPixels : 64;
    _height = pSurface ? pSurface->heightInPixels : 64;
    ZeroSurface *surfaces[4] = {pSurface};
    _pTexGroup = pButton ? pButton : ZeroTexGroup::Create(surfaces, 1);
    ZeroTextureStage *stages[eTileCount] = {surfaceStagesNoTile, surfaceStagesTileU, surfaceStagesTileV,
            surfaceStagesTileUV};
    for (int i = 0; i < eTileCount; i++)
        _pStateGroup[i] = ZeroStateGroup::Create(MTL_FLAG_CUSTOM, renderStates, stages[i], nullptr, nullptr, nullptr);
    _pMaterial3D = pVideo->CreateMaterial(ZeroMaterialDesc(CRC("Material"), AttribData(0x12f8u), 0, nullptr, 0));
    _pMaterial2D = pVideo->CreateMaterial(ZeroMaterialDesc(CRC("Material"), AttribData(0x12f8u), 0, nullptr, 0));
    SetTileType(eNoTile);
    if (pSurface)
        pSurface->Release();
    SetMipMapLODBias(0.0f);
}

CUITexture::~CUITexture() {
    if (_pMaterial3D)
        _pMaterial3D->Release();
    if (_pMaterial2D)
        _pMaterial2D->Release();
}

// The bias is written into the state group's stage: a float in an int, as Direct3D has it.
void CUITexture::SaveMipMapLODBias() {
    _lastMipMapLODBias = _pMaterial3D->_pStateGroups[0]->_pTStates[0][g_mipmapbiasIndex].value;
}

void CUITexture::RestoreMipMapLODBias() {
    _pMaterial3D->_pStateGroups[0]->_pTStates[0][g_mipmapbiasIndex].value = _lastMipMapLODBias;
}

void CUITexture::SetMipMapLODBias(float bias) {
    _pMaterial3D->_pStateGroups[0]->_pTStates[0][g_mipmapbiasIndex].value = std::bit_cast<int>(bias);
}

float CUITexture::GetMipMapLODBias() {
    return std::bit_cast<float>(static_cast<int>(surfaceStagesNoTile[g_mipmapbiasIndex].value));
}

void CUITexture::SetTileType(TTileType ttype) {
    for (ZeroMaterial *pMaterial : {_pMaterial3D, _pMaterial2D}) {
        pMaterial->SetStateGroup(_pStateGroup[ttype]);
        pMaterial->SetTexGroup(_pTexGroup);
    }
    _pMaterial3D->AttachShader(9, 0xf);
    _pMaterial2D->AttachShader(0x20, 0xf);
}

CUITexture::CUITexture()
    : _pMaterial3D(nullptr), _pMaterial2D(nullptr), _pStateGroup(), _pTexGroup(nullptr), _width(0), _height(0),
      _isValid(true), _lastMipMapLODBias(0) {}

bool CUITexture::IsValid() {
    return _isValid;  // inlined
}

ZeroMaterial *CUITexture::GetMaterial3D() {
    return _pMaterial3D;  // inlined
}

ZeroMaterial *CUITexture::GetMaterial2D() {
    return _pMaterial2D;  // inlined
}

int CUITexture::GetHeight() {
    return _height;  // inlined
}

int CUITexture::GetWidth() {
    return _width;  // inlined
}

}  // namespace fswth

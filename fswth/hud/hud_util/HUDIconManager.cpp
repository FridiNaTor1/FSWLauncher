#include "fswth/hud/hud_util/HUDIconManager.h"

#include <algorithm>
#include <vector>

#include "fswth/hud/dpadguide/CHUDDPad.h"
#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/hud/hud_util/HUDMatrix2D.h"
#include "fswth/libraries/graphic/graphicxb/XBFlatDraws.h"
#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVector2.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/prompts.h"

namespace fswth {

[[maybe_unused]] static ZeroRenderState s_RenderStates[6] = {ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_ZFUNC, 519),
        ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
[[maybe_unused]] static ZeroTextureStage s_SurfaceStages[14] = {ZeroTextureStage(ZERO_TEXTURESTAGE_TEXTURETRANSFORMFLAGS, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_TEXCOORDINDEX, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG1, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG2, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_COLOROP, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG1, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG2, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAOP, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
[[maybe_unused]] static ZeroTextureStage s_SurfaceStagesBorder[15] = {ZeroTextureStage(ZERO_TEXTURESTAGE_TEXTURETRANSFORMFLAGS, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_TEXCOORDINDEX, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG1, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG2, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_COLOROP, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG1, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG2, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAOP, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_BORDERCOLOR, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
[[maybe_unused]] static ZeroRenderDescriptor *s_lpStaticDesc;
local_players::PerPlayer<HUDIconManager> g_HUDIconManager;

static const char *const MATERAIL_NAME = "HUDIconManagerMaterial";

// As the icon before it with this material was drawn, if there is one
static bool DrawFlat(const ZeroPoint<float> (&corners)[4], const HUDIcon &icon, ZeroColor color, const ZeroMaterial &material) {
    const auto [left, right] = std::minmax({corners[0].x, corners[1].x, corners[2].x, corners[3].x});
    if (right - left >= static_cast<float>(ZeroVideo::GetVideo()->GetWidth()) - 1.0f)
        return false;
    XBFlatDraws &flat = XBFlatDraws::Get();
    const XBFlatDraws::Kind *kind = flat.Find(material);
    const uint32_t texture = kind ? XBFlatDraws::GetTexture(*kind, *icon._pTexGroup) : 0;
    if (!texture)
        return false;
    static constexpr int SQUARE_UVS[4][2] = {{0, 1}, {0, 0}, {1, 0}, {1, 1}};
    uint32_t first;
    auto *to = flat.AddCorners<XBFlatDraws::Corner1000111>(4, first);
    for (int i = 0; i < 4; i++) {
        const float u = icon._UVs[icon._bSquareUVs ? SQUARE_UVS[i][0] : i].x, v = icon._UVs[icon._bSquareUVs ? SQUARE_UVS[i][1] : i].y;
        to[i] = {corners[i].x, corners[i].y, 1.0f, 1.0f, color, CompressUV(u), CompressUV(v)};
    }
    flat.Draw(*kind, first, 4, texture);
    return !flat.IsChecking();
}

static void DrawFan(const ZeroPoint<float> (&corners)[4], const HUDIcon &icon, ZeroColor color, ZeroMaterial *material) {
    if (DrawFlat(corners, icon, color, *material))
        return;
    material->SetTexGroup(icon._pTexGroup);
    ZeroVertexRecord rec;
    s_lpStaticDesc->Lock(1, rec);
    for (const ZeroPoint<float> &corner : corners)
        rec.AddVertexPos(corner.x, corner.y, 1.0f, 1.0f);
    for (int i = 0; i < 4; i++)
        rec.AddVertexColor(color);
    if (icon._bSquareUVs) {
        rec.AddVertexUVCompressed(icon._UVs[0].x, icon._UVs[1].y);
        rec.AddVertexUVCompressed(icon._UVs[0].x, icon._UVs[0].y);
        rec.AddVertexUVCompressed(icon._UVs[1].x, icon._UVs[0].y);
        rec.AddVertexUVCompressed(icon._UVs[1].x, icon._UVs[1].y);
    } else {
        for (const ZeroPoint<float> &uv : icon._UVs)
            rec.AddVertexUVCompressed(uv.x, uv.y);
    }
    s_lpStaticDesc->Unlock();
    ZeroVideo::GetVideo()->Render(*s_lpStaticDesc, material);
    XBFlatDraws::Get().Learn(*material);
}

void HUDIconManager::Setup() {
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    const ZeroMaterialDesc desc(CRC(MATERAIL_NAME), AttribData(0x1208u), 0, nullptr, 0);
    _pShader = XBShaderFactory::Get().FindShader(0x50000010);
    _pMaterial = static_cast<XBCustomMaterial *>(pVideo->CreateMaterial(desc));
    _pStateGroup = ZeroStateGroup::Create(0xf0, s_RenderStates, s_SurfaceStages, nullptr, nullptr, nullptr);
    _pMaterial->_ShaderGroup.setShader(_pShader, GFXMODE_NORMAL, 0);
    _pMaterial->SetStateGroup(_pStateGroup);
    _pBorderMaterial = static_cast<XBCustomMaterial *>(pVideo->CreateMaterial(desc));
    _pBorderStateGroup = ZeroStateGroup::Create(0xf0, s_RenderStates, s_SurfaceStagesBorder, nullptr, nullptr, nullptr);
    _pBorderMaterial->_ShaderGroup.setShader(_pShader, GFXMODE_NORMAL, 0);
    _pBorderMaterial->SetStateGroup(_pBorderStateGroup);
    if (!s_lpStaticDesc) {
        s_lpStaticDesc = new ZeroRenderDescriptor;
        s_lpStaticDesc->primitive = ZERO_PRIMITIVE_TRIANGLEFAN;
        s_lpStaticDesc->format = 0x1000111;
        s_lpStaticDesc->_Codec = 0x50001;
        s_lpStaticDesc->vertexCount = 4;
    }
}

void HUDIconManager::Cleanup() {
    RemoveAllIcons();
    if (_pMaterial)
        _pMaterial->Release();
    if (_pBorderMaterial)
        _pBorderMaterial->Release();
    Clear();
    delete s_lpStaticDesc;
    s_lpStaticDesc = nullptr;
}

// By render order, lowest first. An icon that isn't managed is drawn once and has to be submitted again.
void HUDIconManager::Submit() {
    prompts::UpdateHUDPictures();
    if (!IsValid() || !_bEnable)
        return;
    // (the original goes through all of them once for each order there is)
    static std::vector<HUDIcon *> icons;
    icons.clear();
    for (auto *pNode = _IconList.GetNext(); pNode != &_IconList;) {
        HUDIcon *pIcon = pNode->GetObject();
        pNode = pNode->GetNext();
        if (pIcon->_bVisible && !pIcon->_bOffScreen)
            icons.push_back(pIcon);
        else if (!pIcon->_bManaged)
            pIcon->_ListNode.Unlink();
    }
    std::ranges::stable_sort(icons, {}, [](const HUDIcon *pIcon) { return +pIcon->_RenderOrder; });
    for (HUDIcon *pIcon : icons) {
        const HUDUtil::PlaceMark mark(pIcon->_bPlace ? &pIcon->_Place : nullptr);
        if (pIcon->_pTexGroup && pIcon->_Color.a && pIcon->_Dims.x > 0.0f && pIcon->_Dims.y > 0.0f) {
            if (pIcon->_Orientation == 0.0f)
                SubmitIcon(pIcon);
            else
                SubmitIconOriented(pIcon);
        }
        if (pIcon->_bUseTextLabel && pIcon->_crcTextFont.crc && pIcon->_pTextLabel)
            SubmitIconLabel(pIcon);
        if (!pIcon->_bManaged)
            pIcon->_ListNode.Unlink();
    }
}

void HUDIconManager::SubmitIcon(const HUDIcon *pIcon) {
    XBCustomMaterial *pMaterial = pIcon->_bBorder ? _pBorderMaterial : _pMaterial;
    float x = pIcon->_Pos.x, y = pIcon->_Pos.y;
    if (pIcon->_HUDJustifyFlags & 2)
        x -= pIcon->_Dims.x * 0.5f;
    else if (pIcon->_HUDJustifyFlags & 4)
        x -= pIcon->_Dims.x;
    if (pIcon->_HUDJustifyFlags & 0x20)
        y -= pIcon->_Dims.y * 0.5f;
    else if (pIcon->_HUDJustifyFlags & 0x40)
        y -= pIcon->_Dims.y;
    const float x1 = x + pIcon->_Dims.x, y1 = y + pIcon->_Dims.y;
    if (pIcon->_bShadow) {
        const float dist = static_cast<float>(pIcon->_nShadowDist);
        const ZeroPoint<float> corners[4] = {{x + dist, y1 + dist}, {x + dist, y + dist}, {x1 + dist, y + dist}, {x1 + dist, y1 + dist}};
        DrawFan(corners, *pIcon, ZeroColor(0, 0, 0, pIcon->_Color.a), pMaterial);
    }
    const ZeroPoint<float> corners[4] = {{x, y1}, {x, y}, {x1, y}, {x1, y1}};
    DrawFan(corners, *pIcon, pIcon->_Color, pMaterial);
}

void HUDIconManager::SubmitIconOriented(const HUDIcon *pIcon) {
    const float halfWidth = pIcon->_Dims.x * 0.5f, halfHeight = pIcon->_Dims.y * 0.5f;
    ZeroVector2 pivot(0.0f, 0.0f);
    if (pIcon->_HUDJustifyFlags & 1)
        pivot.x = -halfWidth;
    else if (pIcon->_HUDJustifyFlags & 4)
        pivot.x = halfWidth;
    if (pIcon->_HUDJustifyFlags & 0x10)
        pivot.y = -halfHeight;
    else if (pIcon->_HUDJustifyFlags & 0x40)
        pivot.y = halfHeight;
    HUDMatrix2D mat;
    mat.SetTranslate(ZeroVector2(0.0f - pivot.x, 0.0f - pivot.y));
    mat.Rotate(pIcon->_Orientation).Translate(ZeroVector2(pIcon->_Pos.x, pIcon->_Pos.y));
    XBCustomMaterial *pMaterial = pIcon->_bBorder ? _pBorderMaterial : _pMaterial;
    const auto transform = [&mat](float x, float y) {
        return ZeroPoint<float>(mat._Array[0][0] * x + mat._Array[1][0] * y + mat._Array[2][0],
                mat._Array[0][1] * x + mat._Array[1][1] * y + mat._Array[2][1]);
    };
    const ZeroPoint<float> corners[4] = {transform(-halfWidth, halfHeight), transform(-halfWidth, -halfHeight),
            transform(halfWidth, -halfHeight), transform(halfWidth, halfHeight)};
    DrawFan(corners, *pIcon, pIcon->_Color, pMaterial);
}

void HUDIconManager::SubmitIconLabel(const HUDIcon *pIcon) {
    CUIFont *pFont = CUIFont::GetFont(pIcon->_crcTextFont);
    if (!pFont || !pIcon->_pTextLabel || !ZeroVideo::GetVideo()->_pCamera)
        return;
    float x = pIcon->_Pos.x, y = pIcon->_Pos.y;
    const int flags = ~(pIcon->_HUDJustifyFlags >> 3) & 0x200;
    int width = 1000, height = 0;
    pFont->CalcArea(pIcon->_pTextLabel, width, height, flags, -1);
    if (pIcon->_HUDJustifyFlags & 2)
        x -= static_cast<float>(width) * 0.5f;
    else if (pIcon->_HUDJustifyFlags & 4)
        x -= static_cast<float>(width);
    if (pIcon->_HUDJustifyFlags & 0x20)
        y -= static_cast<float>(height) * 0.5f;
    else if (pIcon->_HUDJustifyFlags & 0x40)
        y -= static_cast<float>(height);
    const ZeroColor &color = pIcon->_Color;
    const ZeroColor shadow(static_cast<unsigned char>(color.r * 0.1f), static_cast<unsigned char>(color.g * 0.1f),
            static_cast<unsigned char>(color.b * 0.1f), color.a);
    pFont->DrawEx(pIcon->_pTextLabel, static_cast<float>(static_cast<int>(x)), static_cast<float>(static_cast<int>(y)), 0, 0,
            color, flags | 2, shadow, -1);
}

void HUDIconManager::Clear() {
    _pMaterial = nullptr;
    _pBorderMaterial = nullptr;
    _pShader = nullptr;
    _pStateGroup = nullptr;
    _pBorderStateGroup = nullptr;
    _bEnable = true;
}

void HUDIconManager::SubmitFan(const HUD_VERTEX *pVertList, int numVerts, ZeroTexGroup *pTexGroup) {
    _pBorderMaterial->SetTexGroup(pTexGroup);
    const unsigned int vertexCount = s_lpStaticDesc->vertexCount;
    s_lpStaticDesc->vertexCount = static_cast<unsigned int>(numVerts) & 0x1ffff;
    ZeroVertexRecord rec;
    s_lpStaticDesc->Lock(1, rec);
    for (int i = 0; i < numVerts; i++) {
        rec.AddVertexPos(pVertList[i]._pos.x, pVertList[i]._pos.y, 1.0f, 1.0f);
        rec.AddVertexColor(pVertList[i]._col);
        rec.AddVertexUVCompressed(pVertList[i]._uv.x, pVertList[i]._uv.y);
    }
    s_lpStaticDesc->Unlock();
    ZeroVideo::GetVideo()->Render(*s_lpStaticDesc, _pBorderMaterial);
    s_lpStaticDesc->vertexCount = vertexCount;
}

bool HUDIconManager::IsValid() const {
    return _pMaterial && _pShader && _pStateGroup && _pBorderMaterial && _pBorderStateGroup;
}

void HUDIconManager::Add(HUDIcon *pIcon) {
    pIcon->_ListNode.LinkBefore(&_IconList);
}

void HUDIconManager::Remove(HUDIcon *pIcon) {
    pIcon->_ListNode.Unlink();
}

void HUDIconManager::RemoveAllIcons() {
    _IconList.UnlinkAll();
}

void HUDIconManager::Enable(bool bEnable) {
    _bEnable = bEnable;
}

HUDIconManager::HUDIconManager() {
    _IconList._pObject = nullptr;
    _IconList._pNext = &_IconList;
    _IconList._pPrev = &_IconList;
    _pMaterial = nullptr;
    _pBorderMaterial = nullptr;
    _pShader = nullptr;
    _pStateGroup = nullptr;
    _pBorderStateGroup = nullptr;
    _bEnable = true;
}

}  // namespace fswth

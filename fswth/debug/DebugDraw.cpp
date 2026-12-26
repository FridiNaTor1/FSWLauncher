#include "fswth/debug/DebugDraw.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>

#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVideo.h"

namespace fswth {

static char s_aszTextLines[32][256];
static ZeroMaterial *s_pOverlayMtl;
static ZeroMaterial *s_pNormalMtl;
static ZeroMaterial *s_pScreenMtl;
static int s_nTextLines;
static CUIFont *s_pTextFont;
static ZeroColor s_akTextColors[32];
static Debug::Line2DSet s_kLines2D;
static Debug::LineSet s_kLines;
static Debug::LineSet s_kOverlayLines;
static Debug::TriangleSet s_kTriangles;
static Debug::SphereSet s_kSpheres;
static Debug::SphereSet s_kOverlaySpheres;

// The sets keep the capacity of the last frame: what is over it is left out once, then there is room for all
template <typename T>
static void Reserve(T *&pItems, int &count, int &allocated) {
    if (allocated < count) {
        delete[] pItems;
        allocated = (count + 255) & ~255;
        pItems = new T[allocated];
    }
    count = 0;
}

template <typename T>
static void Free(T *&pItems, int &count, int &allocated) {
    delete[] pItems;
    pItems = nullptr;
    count = allocated = 0;
}

// `draw` adds the vertices of one item, `perItem` of them
template <typename T, typename Draw>
static void DrawItems(const T *pItems, int count, int perItem, int batch, ZeroPrimitiveType primitive, unsigned int format,
        ZeroMaterial *pMaterial, Draw draw) {
    if (count <= 0)
        return;
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    pVideo->SetMatrices(&GetIdentityMatrix(), 1);
    for (int first = 0; first < count; first += batch) {
        const int items = std::min(count - first, batch);
        ZeroRenderDescriptor desc;
        desc.primitive = primitive;
        desc.format = format;
        desc.vertexCount = static_cast<unsigned int>(items * perItem);
        ZeroVertexRecord rec;
        desc.Lock(1, rec);
        for (int i = first; i < first + items; i++)
            draw(rec, pItems[i]);
        desc.Unlock();
        pVideo->Render(desc, pMaterial);
    }
}

void Debug::Line2DSet::Draw(ZeroCamera *, ZeroMaterial *pMaterial) {
    DrawItems(_pLines, std::min(_nLines, _nAllocatedLines), 2, 512, ZERO_PRIMITIVE_LINELIST, 0x11, pMaterial,
            [](ZeroVertexRecord &rec, const Line2DData &line) {
                for (const ZeroVector2 &point : line.akPoints) {
                    rec.AddVertexPos(point.x, point.y, 0.0f, 1.0f);
                    rec.AddVertexColor(line.kColor);
                }
            });
    Reserve(_pLines, _nLines, _nAllocatedLines);
}

void Debug::LineSet::Add(const ZeroVector3 &kP1, const ZeroVector3 &kP2, const ZeroColor &kColor) {
    if (_nLines < _nAllocatedLines)
        _pLines[_nLines] = {{kP1, kP2}, kColor};
    _nLines++;
}

void Debug::LineSet::Draw(ZeroCamera *, ZeroMaterial *pMaterial) {
    DrawItems(_pLines, std::min(_nLines, _nAllocatedLines), 2, 512, ZERO_PRIMITIVE_LINELIST, 0x10, pMaterial,
            [](ZeroVertexRecord &rec, const LineData &line) {
                for (const ZeroVector3 &point : line.akPoints) {
                    rec.AddVertexPos(point);
                    rec.AddVertexColor(line.kColor);
                }
            });
    Reserve(_pLines, _nLines, _nAllocatedLines);
}

void Debug::TriangleSet::Add(const ZeroVector3 &kP1, const ZeroVector3 &kP2, const ZeroVector3 &kP3,
        const ZeroColor &kColor) {
    if (_nTriangles < _nAllocatedTriangles)
        _pTriangles[_nTriangles] = {{kP1, kP2, kP3}, kColor};
    _nTriangles++;
}

void Debug::TriangleSet::Draw(ZeroCamera *, ZeroMaterial *pMaterial) {
    DrawItems(_pTriangles, std::min(_nTriangles, _nAllocatedTriangles), 3, 512, ZERO_PRIMITIVE_TRIANGLELIST, 0x10, pMaterial,
            [](ZeroVertexRecord &rec, const TriangleData &triangle) {
                for (const ZeroVector3 &point : triangle.akPoints) {
                    rec.AddVertexPos(point);
                    rec.AddVertexColor(triangle.kColor);
                }
            });
    Reserve(_pTriangles, _nTriangles, _nAllocatedTriangles);
}

// Circles that face the camera. The original goes on by 32 after each 128, which draws most of them four times.
void Debug::SphereSet::Draw(ZeroCamera *pCamera, ZeroMaterial *pMaterial) {
    const ZeroVector3 up(pCamera->_WorldMtx.up___), right(pCamera->_WorldMtx.right___);
    DrawItems(_pSpheres, std::min(_nSpheres, _nAllocatedSpheres), 64, 128, ZERO_PRIMITIVE_LINELIST, 0x10, pMaterial,
            [&](ZeroVertexRecord &rec, const SphereData &sphere) {
                const ZeroVector3 centre(sphere.kSphere.x, sphere.kSphere.y, sphere.kSphere.z);
                const float radius = sphere.kSphere.w;
                ZeroVector3 last = centre + up * radius;
                for (int i = 1; i <= 32; i++) {
                    const float angle = static_cast<float>(i) * 0.03125f * 6.2831855f;
                    const ZeroVector3 next = centre + up * (std::cos(angle) * radius) + right * (std::sin(angle) * radius);
                    rec.AddVertexPos(last);
                    rec.AddVertexColor(sphere.kColor);
                    rec.AddVertexPos(next);
                    rec.AddVertexColor(sphere.kColor);
                    last = next;
                }
            });
    Reserve(_pSpheres, _nSpheres, _nAllocatedSpheres);
}

void Debug::Setup() {
    static ZeroRenderState s_ScreenStates[6] = {ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0),
            ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0),
            ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0),
            ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
    static ZeroTextureStage s_ScreenStages[10] = {ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 3),
            ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 3), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSW, 3),
            ZeroTextureStage(ZERO_TEXTURESTAGE_COLOROP, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAOP, 2),
            ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG1, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG2, 2),
            ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG1, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG2, 2),
            ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
    static ZeroRenderState s_OverlayStates[2] = {ZeroRenderState(ZERO_RENDERSTATE_ZFUNC, 0x207),
            ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    s_pScreenMtl = pVideo->CreateMaterial(ZeroMaterialDesc(CalcLowerCRC("DebugNormalMaterial"), AttribData(0x14), 0, nullptr, 0));
    s_pScreenMtl->SetStateGroup(ZeroStateGroup::Create(8, s_ScreenStates, s_ScreenStages, nullptr, nullptr, nullptr));
    s_pNormalMtl = pVideo->CreateMaterial(ZeroMaterialDesc(CalcLowerCRC("DebugNormalMaterial"), AttribData(0x914), 0, nullptr, 0));
    s_pOverlayMtl = pVideo->CreateMaterial(ZeroMaterialDesc(CalcLowerCRC("DebugOverlayMaterial"), AttribData(0x94), 0, nullptr, 0));
    s_pOverlayMtl->SetStateGroup(ZeroStateGroup::Create(0x94, s_OverlayStates, g_TexStatesVColor, nullptr, nullptr, nullptr));
}

void Debug::RenderText(ZeroCamera *) {
    int y = 50;
    for (int i = 0; i < s_nTextLines; i++) {
        if (!s_pTextFont)
            s_pTextFont = CUIFont::GetFont(CRC("CONSOLE"));
        if (!s_pTextFont)
            s_pTextFont = CUIFont::GetFont(CRC("BookAntiguaBold12"));
        if (!s_pTextFont)
            continue;
        ZeroColor shadow(0);
        shadow.a = s_akTextColors[i].a;
        s_pTextFont->Draw(s_aszTextLines[i], 50, y, s_akTextColors[i], 2, shadow, -1);
        y += static_cast<int>(static_cast<float>(s_pTextFont->_header._nHeight) * CUIFont::s_FontScale);
    }
    s_nTextLines = 0;
}

void Debug::Line2D(const ZeroVector2 &kP1, const ZeroVector2 &kP2, const ZeroColor &kColor) {
    s_kLines2D.Add(kP1, kP2, kColor);
}

void Debug::Line(const ZeroVector3 &kP1, const ZeroVector3 &kP2, const ZeroColor &kColor, bool bOverlay) {
    (bOverlay ? s_kOverlayLines : s_kLines).Add(kP1, kP2, kColor);
}

void Debug::Triangle(const ZeroVector3 &kP1, const ZeroVector3 &kP2, const ZeroVector3 &kP3,
        const ZeroColor &kColor) {
    s_kTriangles.Add(kP1, kP2, kP3, kColor);
}

void Debug::Sphere(const ZeroVector3 &kOrigo, float fRadius, const ZeroColor &kColor, bool bOverlay) {
    (bOverlay ? s_kOverlaySpheres : s_kSpheres).Add(kOrigo, fRadius, kColor);
}

void Debug::Box(const ZeroMatrix &kMatrix, const ZeroVector3 &kHalfExtents, const ZeroColor &kColor, bool bOverlay) {
    const ZeroVector3 axes[3] = {ZeroVector3(kMatrix.front___) * kHalfExtents.x, ZeroVector3(kMatrix.up___) * kHalfExtents.y,
            ZeroVector3(kMatrix.right___) * kHalfExtents.z};
    const ZeroVector3 centre(kMatrix.posit___);
    for (int along = 0; along < 3; along++) {
        const ZeroVector3 &a = axes[(along + 1) % 3], &b = axes[(along + 2) % 3];
        for (int side = 0; side < 4; side++) {
            const ZeroVector3 middle = centre + (side & 1 ? a : a * -1.0f) + (side & 2 ? b : b * -1.0f);
            Line(middle - axes[along], middle + axes[along], kColor, bOverlay);
        }
    }
}

// How far in front of the camera
static float DepthOf(const ZeroVector3 &pos) {
    const ZeroMatrix &camera = ZeroVideo::GetVideo()->GetCamera()->_WorldMtx;
    return ZeroVector3(camera.front___).Dot(pos - ZeroVector3(camera.posit___));
}

void Debug::ObjectSphere(ZeroObject *pObject, const ZeroColor &kColor, bool bOverlay) {
    if (pObject->_LocalMtx.size.w == 0.0f)
        return;
    const ZeroVector3 centre = pObject->GetSpherePosition();
    if (DepthOf(centre) >= 0.0f)
        Sphere(centre, pObject->_LocalMtx.size.w, kColor, bOverlay);
}

void Debug::ObjectBox(ZeroObject *pObject, const ZeroColor &kColor, bool bOverlay) {
    const ZeroSphere &local = pObject->_LocalMtx;
    if (local.size.w == 0.0f)
        return;
    ZeroMatrix matrix = pObject->_WorldMtx;
    const ZeroVector3 centre = ZeroVector3(matrix.posit___) + ZeroVector3(matrix.front___) * local.offset.x +
            ZeroVector3(matrix.up___) * local.offset.y + ZeroVector3(matrix.right___) * local.offset.z;
    matrix.posit___ = ZeroVector4(centre, 1.0f);
    if (DepthOf(centre) >= -local.size.w)
        Box(matrix, ZeroVector3(local.size.x, local.size.y, local.size.z), kColor, bOverlay);
}

void Debug::ObjectMatrix(ZeroObject *pObject, bool bOverlay) {
    if (pObject->_LocalMtx.size.w == 0.0f)
        return;
    const ZeroMatrix &matrix = pObject->_WorldMtx;
    const ZeroVector3 centre(matrix.posit___);
    if (DepthOf(centre) < -1.0f)
        return;
    Line(centre, centre + ZeroVector3(matrix.front___) * 0.1f, ZeroColor(0xffff0000), bOverlay);
    Line(centre, centre + ZeroVector3(matrix.up___) * 0.1f, ZeroColor(0xff00ff00), bOverlay);
    Line(centre, centre + ZeroVector3(matrix.right___) * 0.1f, ZeroColor(0xff0000ff), bOverlay);
}

void Debug::Render(ZeroCamera *pCamera) {
    s_kTriangles.Draw(pCamera, s_pOverlayMtl);
    s_kLines.Draw(pCamera, s_pNormalMtl);
    s_kSpheres.Draw(pCamera, s_pNormalMtl);
    s_kOverlayLines.Draw(pCamera, s_pOverlayMtl);
    s_kOverlaySpheres.Draw(pCamera, s_pOverlayMtl);
    s_kLines2D.Draw(pCamera, s_pScreenMtl);
    RenderText(pCamera);
}

void Debug::Discard() {
    s_kTriangles._nTriangles = 0;
    s_kLines._nLines = s_kOverlayLines._nLines = s_kLines2D._nLines = 0;
    s_kSpheres._nSpheres = s_kOverlaySpheres._nSpheres = 0;
    s_nTextLines = 0;
}

float Debug::GetPrintCursorY() {
    if (!s_pTextFont)
        return static_cast<float>(s_nTextLines) * 16.0f + 50.0f;
    return static_cast<float>(static_cast<int>(static_cast<float>(s_pTextFont->_header._nHeight) * CUIFont::s_FontScale)) *
            static_cast<float>(s_nTextLines) + 50.0f;
}

void Debug::Printf(const ZeroColor &kColor, const char *pszString, ...) {
    if (s_nTextLines >= 32)
        return;
    va_list args;
    va_start(args, pszString);
    std::vsnprintf(s_aszTextLines[s_nTextLines], sizeof s_aszTextLines[0], pszString, args);
    va_end(args);
    s_akTextColors[s_nTextLines++] = kColor;
}

bool Debug::ProjectPosition(ZeroCamera *pCamera, const ZeroVector3 &kWorldPos, ZeroVector3 &kScreenPos) {
    const ZeroMatrix &proj = pCamera->GetProjMatrix();
    const ZeroMatrix &camera = pCamera->_WorldMtx;
    const ZeroVector3 way = kWorldPos - ZeroVector3(camera.posit___);
    const float depth = ZeroVector3(camera.front___).Dot(way);
    if (depth < 0.01f)
        return false;
    const auto &pane = pCamera->viewport.pane;
    const float w = 1.0f / depth;
    kScreenPos.y = (0.5f - proj.up___.y * w * ZeroVector3(camera.up___).Dot(way) * GetScreenTall() * 0.5f) *
            static_cast<float>(pane.y1 - pane.y0 + 1);
    kScreenPos.x = static_cast<float>(pane.x1 - pane.x0 + 1) *
            (proj.right___.x * w * ZeroVector3(camera.right___).Dot(way) * GetScreenWide() + 1.0f) * 0.5f;
    kScreenPos.z = 0.0f;
    return true;
}

void Debug::Cleanup() {
    s_kTriangles.Cleanup();
    s_kLines.Cleanup();
    s_kSpheres.Cleanup();
    s_kOverlayLines.Cleanup();
    s_kOverlaySpheres.Cleanup();
    s_kLines2D.Cleanup();
    s_pTextFont = nullptr;
    for (ZeroMaterial **ppMaterial : {&s_pScreenMtl, &s_pNormalMtl, &s_pOverlayMtl}) {
        if (*ppMaterial)
            (*ppMaterial)->Release();
        *ppMaterial = nullptr;
    }
}

Debug::SphereSet::SphereSet() : _nSpheres(0), _nAllocatedSpheres(0), _pSpheres(nullptr) {}

void Debug::SphereSet::Cleanup() {
    Free(_pSpheres, _nSpheres, _nAllocatedSpheres);  // inlined
}

void Debug::SphereSet::Add(const ZeroVector3 &origo, float radius, const ZeroColor &color) {
    if (_nSpheres < _nAllocatedSpheres)  // inlined
        _pSpheres[_nSpheres] = {ZeroVector4(origo, radius), color};
    _nSpheres++;
}

Debug::TriangleSet::TriangleSet() : _nTriangles(0), _nAllocatedTriangles(0), _pTriangles(nullptr) {}

void Debug::TriangleSet::Cleanup() {
    Free(_pTriangles, _nTriangles, _nAllocatedTriangles);  // inlined
}

Debug::LineSet::LineSet() : _nLines(0), _nAllocatedLines(0), _pLines(nullptr) {}

void Debug::LineSet::Cleanup() {
    Free(_pLines, _nLines, _nAllocatedLines);  // inlined
}

Debug::Line2DSet::Line2DSet() : _nLines(0), _nAllocatedLines(0), _pLines(nullptr) {}

void Debug::Line2DSet::Cleanup() {
    Free(_pLines, _nLines, _nAllocatedLines);  // inlined
}

void Debug::Line2DSet::Add(const ZeroVector2 &p1, const ZeroVector2 &p2, const ZeroColor &color) {
    if (_nLines < _nAllocatedLines)  // inlined
        _pLines[_nLines] = {{p1, p2}, color};
    _nLines++;
}

}  // namespace fswth
